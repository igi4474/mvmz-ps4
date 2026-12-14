// The JIT probe's marker files (src/host/jitprobe.c): the marker exists only while the probe's own
// call runs, so nothing that happens later (a game crashing) can turn the JIT off; a marker left
// by a run the probe itself ended turns it off; retry clears that.
// Prints "RESULT: all N passed".
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include "host/jitprobe.h"

static int g_n, g_fail;
static void check(const char *name, int ok)
{
    g_n++;
    if (!ok)
        g_fail++;
    printf("%s %s\n", ok ? "ok" : "FAIL", name);
}

static int exists(const char *dir, const char *name)
{
    char p[512];
    snprintf(p, sizeof p, "%s/%s", dir, name);
    struct stat st;
    return stat(p, &st) == 0;
}

static void touch(const char *dir, const char *name)
{
    char p[512];
    snprintf(p, sizeof p, "%s/%s", dir, name);
    FILE *f = fopen(p, "wb");
    if (f)
        fclose(f);
}

// inside the probe's window (review finding 10): the marker is already on disk, and a fault on
// another thread is that thread's crash, not the probe's
static const char *g_hook_dir;
static int g_hook_saw_marker;
static void *segv_thread(void *arg)
{
    (void)arg;
    *(volatile int *)0 = 1;
    return NULL;
}
static void hook_check_marker(void)
{
    g_hook_saw_marker = exists(g_hook_dir, MVMZ_JIT_MARKER_RUNNING);
}
static void hook_other_thread_faults(void)
{
    pthread_t t;
    if (pthread_create(&t, NULL, segv_thread, NULL) == 0)
        pthread_join(t, NULL);
}

// a child process runs the probe, then ends as `how` says; returns the probe's result
static int probe_in_child(const char *dir, int how)
{
    int fd[2];
    if (pipe(fd))
        return -1;
    pid_t pid = fork();
    if (pid == 0) {
        close(fd[0]);
        int r = mvmz_jit_probe(dir);
        if (write(fd[1], &r, sizeof r) != sizeof r)
            _exit(9);
        if (how == 1)
            abort();                  // the game crashes after the probe
        if (how == 2)
            *(volatile int *)0 = 1;   // a segfault after the probe
        _exit(0);
    }
    close(fd[1]);
    int r = -1;
    if (read(fd[0], &r, sizeof r) != sizeof r)
        r = -1;
    close(fd[0]);
    int st;
    waitpid(pid, &st, 0);
    return r;
}

// a child runs the probe with the hook; returns its wait status, *r the probe's result (-1 none)
static int probe_with_hook(const char *dir, void (*hook)(void), int *r)
{
    int fd[2];
    if (pipe(fd))
        return -1;
    pid_t pid = fork();
    if (pid == 0) {
        close(fd[0]);
        mvmz_jit_probe_test_hook = hook;
        int v = mvmz_jit_probe(dir);
        if (write(fd[1], &v, sizeof v) != sizeof v)
            _exit(9);
        _exit(0);
    }
    close(fd[1]);
    *r = -1;
    if (read(fd[0], r, sizeof *r) != sizeof *r)
        *r = -1;
    close(fd[0]);
    int st = 0;
    waitpid(pid, &st, 0);
    return st;
}

int main(void)
{
    char dir[] = "/tmp/mvmz-jitprobe-XXXXXX";
    if (!mkdtemp(dir)) {
        printf("FAIL mkdtemp\n");
        return 1;
    }

    check("probe passes here", mvmz_jit_probe(dir) == MVMZ_JIT_PASSED);
    check("no marker after the probe", !exists(dir, MVMZ_JIT_MARKER_RUNNING) && !exists(dir, MVMZ_JIT_MARKER_FAILED));

    check("a crash (abort) after the probe: the probe had passed", probe_in_child(dir, 1) == MVMZ_JIT_PASSED);
    check("... and left no marker", !exists(dir, MVMZ_JIT_MARKER_RUNNING) && !exists(dir, MVMZ_JIT_MARKER_FAILED));
    check("a segfault after the probe: passed", probe_in_child(dir, 2) == MVMZ_JIT_PASSED);
    check("... no marker", !exists(dir, MVMZ_JIT_MARKER_RUNNING) && !exists(dir, MVMZ_JIT_MARKER_FAILED));
    check("the next start after those crashes still passes", mvmz_jit_probe(dir) == MVMZ_JIT_PASSED);

    // the probe's own call ended the process: the marker stays, the next start counts it as failed
    touch(dir, MVMZ_JIT_MARKER_RUNNING);
    check("a leftover marker: failed now", mvmz_jit_probe(dir) == MVMZ_JIT_FAILED_NOW);
    check("... becomes the failed marker", !exists(dir, MVMZ_JIT_MARKER_RUNNING) && exists(dir, MVMZ_JIT_MARKER_FAILED));
    check("later starts: failed before, no probe", mvmz_jit_probe(dir) == MVMZ_JIT_FAILED_BEFORE);
    check("state without probing: failed", mvmz_jit_probe_state(dir) == MVMZ_JIT_FAILED_BEFORE);

    check("retry clears the markers", mvmz_jit_probe_reset(dir) == 0 && !exists(dir, MVMZ_JIT_MARKER_FAILED) &&
                                          !exists(dir, MVMZ_JIT_MARKER_RUNNING));
    check("state after retry: not failed", mvmz_jit_probe_state(dir) == MVMZ_JIT_PASSED);
    check("the probe after retry passes", mvmz_jit_probe(dir) == MVMZ_JIT_PASSED);
    check("retry with nothing to clear is fine", mvmz_jit_probe_reset(dir) == 0);

    g_hook_dir = dir;
    mvmz_jit_probe_test_hook = hook_check_marker;
    check("the marker is on disk before the call", mvmz_jit_probe(dir) == MVMZ_JIT_PASSED && g_hook_saw_marker);
    mvmz_jit_probe_test_hook = NULL;
    {
        int r, st = probe_with_hook(dir, hook_other_thread_faults, &r);
        check("a segfault on another thread during the probe ends the process with SIGSEGV",
              WIFSIGNALED(st) && WTERMSIG(st) == SIGSEGV && r == -1);
        // that run died inside the window: its marker is left, as for any end of the probe's call
        check("... and the next start counts it as failed", mvmz_jit_probe(dir) == MVMZ_JIT_FAILED_NOW);
        mvmz_jit_probe_reset(dir);
    }

    // a folder the probe cannot write to: it must not run the code without its marker
    char ro[600];
    snprintf(ro, sizeof ro, "%s/missing/deeper", dir);
    check("no marker can be written: the probe does not run, no JIT", mvmz_jit_probe(ro) == MVMZ_JIT_REFUSED);

    char cmd[600];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir);
    if (system(cmd)) {
    }
    if (g_fail)
        printf("RESULT: FAIL (%d of %d)\n", g_fail, g_n);
    else
        printf("RESULT: all %d passed\n", g_n);
    return g_fail != 0;
}
