// Can this process run JIT code? Checked once at start-up by the app with both engines
// (src/js/engine.h): JavaScriptCore needs executable memory for its JIT, and without its JIT it is
// slower than QuickJS, so the launcher runs JSC only when this says yes. Some jailbreaks refuse
// executable memory. As PS4 run 3 measured (spike/execmem.c), the way JSC asks for it: one
// anonymous mmap readable, writable and executable (our JSC build's OSAllocator); a few bytes of
// code are written there and called.
//
// A refused execute may kill the process instead of raising a signal we can catch. So a marker
// file is written immediately before the call and removed immediately after it: it exists only
// while the probe's own call runs. A start that finds it knows the probe ended the previous run,
// and the probe then counts as failed for good (the ".failed" marker), whatever the settings ask,
// so a forced JSC cannot crash the app at every start. Nothing after the probe (a game crashing,
// JSC itself) can leave the marker behind. "Retry JIT check" (in-game menu) removes the markers.
// If the marker cannot be written or removed, the probe answers no JIT: it never runs the code
// unguarded, and a marker it could not remove would wrongly turn the JIT off at the next start.
// The marker is flushed to disk (file and folder) before the call: a refused execute that hung or
// rebooted the console would otherwise lose it, and the next start would probe and crash again.
//
// The signal handlers are process-wide but live only around the call, installed after the marker,
// and they act only for a fault on the probing thread: a fault on another thread (SDL's threads run
// by then) puts the previous handler back and returns, so that thread faults again and ends the
// app as it would have, never jumping onto this thread's stack.
//
// SPDX-License-Identifier: GPL-3.0-or-later
#include "host/jitprobe.h"

#include <fcntl.h>
#include <setjmp.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include "host/log.h"

#ifndef MAP_ANON
#define MAP_ANON MAP_ANONYMOUS
#endif

static const uint8_t k_code[] = {0xB8, 0x2A, 0x00, 0x00, 0x00, 0xC3};   // mov eax, 42; ret
static sigjmp_buf g_jmp;
static volatile sig_atomic_t g_sig;
static _Thread_local volatile sig_atomic_t t_probing;   // set on the probing thread around the call
static struct sigaction g_old_segv, g_old_bus, g_old_ill;
void (*mvmz_jit_probe_test_hook)(void);

static void on_signal(int sig)
{
    if (!t_probing) {
        // another thread's fault: not ours to catch; the previous handler takes the retried fault
        sigaction(sig, sig == SIGSEGV ? &g_old_segv : sig == SIGBUS ? &g_old_bus : &g_old_ill, NULL);
        return;
    }
    t_probing = 0;
    g_sig = sig;
    siglongjmp(g_jmp, 1);
}


static void path_of(char *out, size_t sz, const char *dir, const char *name)
{
    snprintf(out, sz, "%s/%s", dir, name);
}

static int file_exists(const char *path)
{
    struct stat st;
    return stat(path, &st) == 0;
}

// The folder's entry for a new or removed file reaches the disk. Best effort: a system that cannot
// sync a folder still has the file's own data flushed.
static void sync_dir(const char *dir)
{
    int fd = open(dir, O_RDONLY);
    if (fd < 0)
        return;
    if (fsync(fd) != 0)
        mvmz_log("jit-probe: cannot sync the folder %s", dir);
    close(fd);
}

// Writes the marker and flushes it to disk. 0 when it is there for sure.
static int write_marker(const char *path, const char *dir)
{
    int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd < 0)
        return -1;
    static const char text[] = "the JIT probe was running\n";
    int ok = write(fd, text, sizeof text - 1) == (ssize_t)(sizeof text - 1);
    ok = fsync(fd) == 0 && ok;
    ok = close(fd) == 0 && ok;
    if (ok)
        sync_dir(dir);
    return ok ? 0 : -1;
}

int mvmz_jit_probe_state(const char *dir)
{
    char failed[600];
    path_of(failed, sizeof failed, dir, MVMZ_JIT_MARKER_FAILED);
    return file_exists(failed) ? MVMZ_JIT_FAILED_BEFORE : MVMZ_JIT_PASSED;
}

int mvmz_jit_probe_reset(const char *dir)
{
    char running[600], failed[600];
    path_of(running, sizeof running, dir, MVMZ_JIT_MARKER_RUNNING);
    path_of(failed, sizeof failed, dir, MVMZ_JIT_MARKER_FAILED);
    remove(running);
    remove(failed);
    int left = file_exists(running) || file_exists(failed);
    mvmz_log("jit-probe: retry asked: markers %s; the next start probes again", left ? "NOT removed" : "removed");
    return left ? -1 : 0;
}

int mvmz_jit_probe(const char *dir)
{
    char running[600], failed[600];
    path_of(running, sizeof running, dir, MVMZ_JIT_MARKER_RUNNING);
    path_of(failed, sizeof failed, dir, MVMZ_JIT_MARKER_FAILED);
    if (file_exists(running)) {
        mvmz_log("jit-probe: the probe ended the previous run: no JIT from now on (\"Retry JIT check\" in the menu probes again)");
        if (rename(running, failed) != 0)
            mvmz_log("jit-probe: cannot rename %s", running);
        sync_dir(dir);
        return MVMZ_JIT_FAILED_NOW;
    }
    if (file_exists(failed)) {
        mvmz_log("jit-probe: failed before (%s): no JIT", failed);
        return MVMZ_JIT_FAILED_BEFORE;
    }
    const size_t len = 16384;
    void *p = mmap(NULL, len, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (p == MAP_FAILED) {
        mvmz_log("jit-probe: mmap RWX refused: no JIT");
        return MVMZ_JIT_REFUSED;
    }
    memcpy(p, k_code, sizeof k_code);

    // the marker: on disk before the call (and before any handler), removed just after it
    int r = -1;
    int marked = write_marker(running, dir) == 0;
    g_sig = 0;
    if (marked) {
        mvmz_log("jit-probe: calling code in RWX memory");
        struct sigaction sa;
        memset(&sa, 0, sizeof sa);
        sa.sa_handler = on_signal;
        sigemptyset(&sa.sa_mask);
        sigaction(SIGSEGV, &sa, &g_old_segv);
        sigaction(SIGBUS, &sa, &g_old_bus);
        sigaction(SIGILL, &sa, &g_old_ill);
        if (sigsetjmp(g_jmp, 1) == 0) {
            t_probing = 1;
            if (mvmz_jit_probe_test_hook)
                mvmz_jit_probe_test_hook();
            r = ((int (*)(void))p)();
        }
        t_probing = 0;
        sigaction(SIGSEGV, &g_old_segv, NULL);
        sigaction(SIGBUS, &g_old_bus, NULL);
        sigaction(SIGILL, &g_old_ill, NULL);
    }
    int sig = (int)g_sig;
    int removed = 0;
    if (marked && !sig) {
        removed = remove(running) == 0 && !file_exists(running);
        if (removed)
            sync_dir(dir);
    }
    munmap(p, len);

    if (!marked) {
        remove(running);
        mvmz_log("jit-probe: cannot write %s: the code is not run unguarded, no JIT", running);
        return MVMZ_JIT_REFUSED;
    }
    if (sig) {
        mvmz_log("jit-probe: the call raised signal %d: no JIT from now on (\"Retry JIT check\" in the menu probes again)", sig);
        if (rename(running, failed) != 0)
            mvmz_log("jit-probe: cannot rename %s", running);
        sync_dir(dir);
        return MVMZ_JIT_REFUSED;
    }
    if (!removed) {
        mvmz_log("jit-probe: cannot remove %s: no JIT this run (the marker would turn it off at the next start)", running);
        return MVMZ_JIT_REFUSED;
    }
    mvmz_log("jit-probe: RWX code runs (returned %d)", r);
    return r == 42 ? MVMZ_JIT_PASSED : MVMZ_JIT_REFUSED;
}
