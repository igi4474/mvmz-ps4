// Can this process run JIT code? Checked once at start-up by the app with both engines
// (src/js/engine.h): JavaScriptCore needs executable memory for its JIT, and without its JIT it is
// slower than QuickJS, so the launcher runs JSC only when this says yes. Some jailbreaks refuse
// executable memory. As PS4 run 3 measured (spike/execmem.c), the way JSC asks for it: one
// anonymous mmap readable, writable and executable (our JSC build's OSAllocator); a few bytes of
// code are written there and called.
//
// A refused execute may kill the process instead of raising a signal we can catch, so a marker file
// is written before the call and removed after it. A start that finds it knows the probe ended the
// previous run: the probe then counts as failed for good (the ".failed" file; delete it to probe
// again), whatever the settings ask, so a forced JSC cannot crash the app at every start.
//
// SPDX-License-Identifier: GPL-3.0-or-later
#include <setjmp.h>
#include <signal.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>

#include "host/fileio.h"
#include "host/log.h"
#include "platform/ps4/ps4.h"

#ifndef MAP_ANON
#define MAP_ANON MAP_ANONYMOUS
#endif

#define RUNNING MVMZ_PS4_DATA "/jit-probe.running"
#define FAILED MVMZ_PS4_DATA "/jit-probe.failed"

static const uint8_t k_code[] = {0xB8, 0x2A, 0x00, 0x00, 0x00, 0xC3};   // mov eax, 42; ret
static sigjmp_buf g_jmp;
static volatile sig_atomic_t g_sig;

static void on_signal(int sig)
{
    g_sig = sig;
    siglongjmp(g_jmp, 1);
}

static void write_file(const char *path, const char *text)
{
    FILE *f = fopen(path, "wb");
    if (f) {
        fputs(text, f);
        fclose(f);
    }
}

int mvmz_ps4_jit_probe(void)
{
    if (mvmz_file_exists(RUNNING) == 1) {
        mvmz_log("jit-probe: the probe ended the previous run: no JIT from now on (delete %s to probe again)", FAILED);
        rename(RUNNING, FAILED);
        mvmz_ps4_notify("mvmz: this system refused JIT code: games run on QuickJS");
        return 0;
    }
    if (mvmz_file_exists(FAILED) == 1) {
        mvmz_log("jit-probe: failed before (%s): no JIT", FAILED);
        return 0;
    }
    const size_t len = 16384;
    void *p = mmap(NULL, len, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (p == MAP_FAILED) {
        mvmz_log("jit-probe: mmap RWX refused: no JIT");
        return 0;
    }
    memcpy(p, k_code, sizeof k_code);
    write_file(RUNNING, "the JIT probe was running\n");

    struct sigaction sa, old_segv, old_bus, old_ill;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_signal;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGSEGV, &sa, &old_segv);
    sigaction(SIGBUS, &sa, &old_bus);
    sigaction(SIGILL, &sa, &old_ill);
    int r = -1;
    g_sig = 0;
    if (sigsetjmp(g_jmp, 1) == 0) {
        mvmz_log("jit-probe: calling code in RWX memory");
        r = ((int (*)(void))p)();
    }
    sigaction(SIGSEGV, &old_segv, NULL);
    sigaction(SIGBUS, &old_bus, NULL);
    sigaction(SIGILL, &old_ill, NULL);
    munmap(p, len);

    if (g_sig) {
        mvmz_log("jit-probe: the call raised signal %d: no JIT from now on (delete %s to probe again)", (int)g_sig,
                 FAILED);
        rename(RUNNING, FAILED);
        return 0;
    }
    remove(RUNNING);
    mvmz_log("jit-probe: RWX code runs (returned %d)", r);
    return r == 42;
}
