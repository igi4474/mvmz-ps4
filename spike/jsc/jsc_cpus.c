// mvmz-ps4 JSC trial (PS4 only): which cores and priorities the game thread and JSC's helper
// threads (compilers, GC markers) run with, and options to separate them.
//
// docs/JSC-STUDY.md §12.2-12.3: with more compiler threads the same compiles took twice as long
// and the game thread's frames grew. JSC's threads start on cores 0 to 5 and run at the game
// thread's priority (JSC sets priorities only on Darwin), so whatever lands on the game thread's
// core competes with it as an equal. The FreeBSD cpuset syscalls are not there (ENOSYS); libkernel's
// scePthread affinity and priority calls are used instead (OrbisPthread is pthread_t).
//
// Every thread started through pthread_create (linked with --wrap=pthread_create) logs its CPU,
// mask and priority when it starts. Options (jsc-trial.txt):
//   MVMZ_TRIAL_SPREAD=1       game thread pinned to one core (MVMZ_TRIAL_GAME_CPU, else the one it
//                             runs on), new threads to the game thread's other cores
//   MVMZ_TRIAL_HELPER_PRIO=n  new threads at priority n (256 highest .. 767 lowest)
//
// SPDX-License-Identifier: GPL-3.0-or-later
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "host/clock.h"
#include "host/log.h"

// libkernel (OpenOrbis' header declares some of these without parameters)
int32_t sceKernelGetCurrentCpu(void);
int scePthreadGetaffinity(pthread_t thread, uint64_t *mask);
int scePthreadSetaffinity(pthread_t thread, uint64_t mask);
int scePthreadGetprio(pthread_t thread, int *prio);
int scePthreadSetprio(pthread_t thread, int prio);

static volatile int g_wrap_on;
static uint64_t g_helper_mask;   // 0: new threads keep what they inherit
static int g_helper_prio;        // 0: likewise
static int g_thread_n;

static void self_state(uint64_t *mask, int *prio)
{
    *mask = 0;
    *prio = -1;
    scePthreadGetaffinity(pthread_self(), mask);
    scePthreadGetprio(pthread_self(), prio);
}

void jsc_cpus_log(const char *what)
{
    uint64_t m;
    int p;
    self_state(&m, &p);
    mvmz_log("jsc-cpus: %s: cpu %d, mask %#llx, prio %d", what, sceKernelGetCurrentCpu(), (unsigned long long)m, p);
}

static long env_long(const char *name, long dflt)
{
    const char *s = getenv(name);
    return s && *s ? strtol(s, NULL, 0) : dflt;
}

// The game thread, before any engine starts.
void jsc_cpus_setup(void)
{
    mvmz_log("jsc-cpus: sysconf(_SC_NPROCESSORS_ONLN) %ld", sysconf(_SC_NPROCESSORS_ONLN));
    jsc_cpus_log("game thread at start");
    uint64_t avail;
    int prio;
    self_state(&avail, &prio);
    if (env_long("MVMZ_TRIAL_SPREAD", 0) == 1) {
        long cpu = env_long("MVMZ_TRIAL_GAME_CPU", sceKernelGetCurrentCpu());
        uint64_t game = cpu >= 0 && cpu < 64 ? 1ull << cpu : 0;
        if (game && (avail & game) && (avail & ~game)) {
            int e = scePthreadSetaffinity(pthread_self(), game);
            g_helper_mask = avail & ~game;
            mvmz_log("jsc-cpus: spread: game thread to %#llx (rc %#x), new threads to %#llx", (unsigned long long)game,
                     e, (unsigned long long)g_helper_mask);
            jsc_cpus_log("game thread after spread");
        } else
            mvmz_log("jsc-cpus: spread: not possible (cpu %ld, mask %#llx)", cpu, (unsigned long long)avail);
    }
    g_helper_prio = (int)env_long("MVMZ_TRIAL_HELPER_PRIO", 0);
    if (g_helper_prio)
        mvmz_log("jsc-cpus: new threads at priority %d (game thread %d)", g_helper_prio, prio);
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
    uint64_t m0, m1;
    int p0, p1, em = 0, ep = 0;
    self_state(&m0, &p0);
    if (g_helper_mask)
        em = scePthreadSetaffinity(pthread_self(), g_helper_mask);
    if (g_helper_prio)
        ep = scePthreadSetprio(pthread_self(), g_helper_prio);
    self_state(&m1, &p1);
    mvmz_log("jsc-cpus: thread %d starts: cpu %d, mask %#llx -> %#llx (rc %#x), prio %d -> %d (rc %#x)", t.n,
             sceKernelGetCurrentCpu(), (unsigned long long)m0, (unsigned long long)m1, em, p0, p1, ep);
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

// malloc under threads (study §12.5): the same allocate/free work on n threads at once, as JSC's
// compiler and GC threads do next to the game thread. With one global allocator lock the total
// rate does not grow with n. Logs the rate for each n; before jsc_cpus_setup (no thread logs).
#define MB_OPS 400000
#define MB_LIVE 256

static void *malloc_worker(void *arg)
{
    unsigned seed = (unsigned)(uintptr_t)arg * 2654435761u + 1;
    void *live[MB_LIVE] = {0};
    for (int i = 0; i < MB_OPS; i++) {
        seed = seed * 1103515245u + 12345u;
        int k = (seed >> 8) % MB_LIVE;
        free(live[k]);
        live[k] = malloc(16 + ((seed >> 16) % 496));   // 16 to 511 bytes, as compiler nodes
        if (live[k])
            *(volatile char *)live[k] = 1;
    }
    for (int k = 0; k < MB_LIVE; k++)
        free(live[k]);
    return NULL;
}

void jsc_cpus_malloc_bench(void)
{
    static const int ns[] = {1, 2, 4, 5};
    char line[256];
    int o = snprintf(line, sizeof line, "jsc-cpus: malloc+free, M ops/s in total by threads:");
    for (unsigned j = 0; j < sizeof ns / sizeof ns[0]; j++) {
        int n = ns[j];
        pthread_t t[8];
        double t0 = mvmz_mono_ms();
        int started = 0;
        for (; started < n; started++)
            if (pthread_create(&t[started], NULL, malloc_worker, (void *)(uintptr_t)(started + 1)))
                break;
        for (int i = 0; i < started; i++)
            pthread_join(t[i], NULL);
        double ms = mvmz_mono_ms() - t0;
        o += snprintf(line + o, sizeof line - o, " %d: %.1f (%.0f ms)", started, 2.0 * MB_OPS * started / ms / 1000.0, ms);
    }
    mvmz_log("%s", line);
}
