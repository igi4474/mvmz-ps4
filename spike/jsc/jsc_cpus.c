// mvmz-ps4 JSC trial (PS4 only): which cores the game thread and JSC's helper threads run on.
//
// Third console run (docs/JSC-STUDY.md §12.2): with more compiler threads the same compiles took twice
// as long and the game thread's frames grew, as if every thread shared one or two cores. Threads
// inherit their creator's CPU mask, so JSC's compiler and GC threads (created from the game
// thread) may all be pinned where the game thread is. This logs the masks (FreeBSD cpuset
// syscalls), and every thread started through pthread_create (linked with
// --wrap=pthread_create) logs its CPU and mask when it starts. With MVMZ_TRIAL_SPREAD=1 the game
// thread is pinned to the core it runs on and new threads get the process's other cores.
//
// SPDX-License-Identifier: GPL-3.0-or-later
#include <errno.h>
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/syscall.h>
#include <orbis/libkernel.h>

#include "host/log.h"

// FreeBSD <sys/cpuset.h>
#define CPU_LEVEL_ROOT 1
#define CPU_LEVEL_CPUSET 2
#define CPU_LEVEL_WHICH 3
#define CPU_WHICH_TID 1
#define CPU_WHICH_PID 2

static int cpuset_get(int level, int which, uint64_t *mask)
{
    uint64_t m[2] = {0, 0};
    long r = syscall(SYS_cpuset_getaffinity, level, which, (int64_t)-1, sizeof m, m);
    *mask = m[0];
    return r == 0 ? 0 : errno;
}

static int thread_set(uint64_t mask)
{
    uint64_t m[2] = {mask, 0};
    long r = syscall(SYS_cpuset_setaffinity, CPU_LEVEL_WHICH, CPU_WHICH_TID, (int64_t)-1, sizeof m, m);
    return r == 0 ? 0 : errno;
}

static volatile int g_wrap_on;
static uint64_t g_helper_mask;   // 0: new threads keep the inherited mask
static int g_thread_n;

void jsc_cpus_log(const char *what)
{
    uint64_t t = 0;
    int e = cpuset_get(CPU_LEVEL_WHICH, CPU_WHICH_TID, &t);
    mvmz_log("jsc-cpus: %s: cpu %d, thread mask %#llx (err %d)", what, sceKernelGetCurrentCpu(),
             (unsigned long long)t, e);
}

// The game thread, before any engine starts.
void jsc_cpus_setup(void)
{
    uint64_t root = 0, proc = 0;
    int er = cpuset_get(CPU_LEVEL_ROOT, CPU_WHICH_PID, &root);
    int ep = cpuset_get(CPU_LEVEL_CPUSET, CPU_WHICH_PID, &proc);
    mvmz_log("jsc-cpus: sysconf(_SC_NPROCESSORS_ONLN) %ld; root mask %#llx (err %d), process mask %#llx (err %d)",
             sysconf(_SC_NPROCESSORS_ONLN), (unsigned long long)root, er, (unsigned long long)proc, ep);
    jsc_cpus_log("game thread at start");
    const char *s = getenv("MVMZ_TRIAL_SPREAD");
    if (s && !strcmp(s, "1")) {
        uint64_t avail = ep == 0 && proc ? proc : root;
        int cpu = sceKernelGetCurrentCpu();
        uint64_t game = cpu >= 0 && cpu < 64 ? 1ull << cpu : 0;
        if (game && (avail & game) && (avail & ~game)) {
            int e = thread_set(game);
            g_helper_mask = avail & ~game;
            mvmz_log("jsc-cpus: spread: game thread to %#llx (err %d), new threads to %#llx",
                     (unsigned long long)game, e, (unsigned long long)g_helper_mask);
            jsc_cpus_log("game thread after spread");
        } else
            mvmz_log("jsc-cpus: spread: not possible (cpu %d, available %#llx)", cpu, (unsigned long long)avail);
    }
    g_wrap_on = 1;
}

struct tramp {
    void *(*fn)(void *);
    void *arg;
    int n;
};

static void *trampoline(void *p)
{
    struct tramp t = *(struct tramp *)p;
    free(p);
    uint64_t before = 0, after = 0;
    cpuset_get(CPU_LEVEL_WHICH, CPU_WHICH_TID, &before);
    int e = -1;
    if (g_helper_mask)
        e = thread_set(g_helper_mask);
    cpuset_get(CPU_LEVEL_WHICH, CPU_WHICH_TID, &after);
    mvmz_log("jsc-cpus: thread %d starts: cpu %d, mask %#llx -> %#llx (set err %d)", t.n, sceKernelGetCurrentCpu(),
             (unsigned long long)before, (unsigned long long)after, e);
    return t.fn(t.arg);
}

int __real_pthread_create(pthread_t *th, const pthread_attr_t *attr, void *(*fn)(void *), void *arg);

int __wrap_pthread_create(pthread_t *th, const pthread_attr_t *attr, void *(*fn)(void *), void *arg)
{
    struct tramp *t = g_wrap_on ? malloc(sizeof *t) : NULL;
    if (!t)
        return __real_pthread_create(th, attr, fn, arg);
    t->fn = fn;
    t->arg = arg;
    t->n = __atomic_add_fetch(&g_thread_n, 1, __ATOMIC_RELAXED);
    int r = __real_pthread_create(th, attr, trampoline, t);
    if (r)
        free(t);
    return r;
}
