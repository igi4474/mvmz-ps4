// Phase 2 measurement: can this process get executable memory (the precondition for any JIT)?
// Three ways, each logged before it is tried (a failed execute may end the process; the log then
// shows the step that did it):
//   1. anonymous mmap with PROT_READ|PROT_WRITE|PROT_EXEC
//   2. anonymous mmap RW, write the code, then mprotect to RX
//   3. PS4 only: the kernel's JIT shared memory (sceKernelJitCreateSharedMemory, an RX view of
//      it and an RW alias), the way Sony's own JIT users map code
// For each mapping that succeeds it writes `mov eax, 42; ret` and calls it.
#include "spike/execmem.h"

#include <stdint.h>
#include <string.h>
#include <sys/mman.h>

#include "host/clock.h"
#include "host/log.h"

#ifndef MAP_ANON
#define MAP_ANON MAP_ANONYMOUS
#endif

static const uint8_t k_code[] = {0xB8, 0x2A, 0x00, 0x00, 0x00, 0xC3};   // mov eax, 42; ret
typedef int (*Fn)(void);

static int try_call(const char *how, void *exec_view)
{
    mvmz_log("execmem: %s: calling the code now", how);
    int r = ((Fn)exec_view)();
    mvmz_log("execmem: %s: EXECUTES (returned %d, want 42)", how, r);
    return r == 42;
}

#ifdef MVMZ_PS4
// libkernel.h declares these without parameters; signatures as Sony's JIT users call them.
int sceKernelJitCreateSharedMemory(const char *name, size_t len, int max_prot, int *fd_out);
int sceKernelJitCreateAliasOfSharedMemory(int fd, int max_prot, int *fd_out);
#endif

int execmem_probe(void)
{
    int ok = 0;
    const size_t len = 16384;
    mvmz_log("execmem: --- probe (a JIT needs one of these) ---");

    // 1. RWX
    mvmz_log("execmem: 1. mmap RWX");
    void *p = mmap(NULL, len, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (p == MAP_FAILED) {
        mvmz_log("execmem: 1. mmap RWX failed");
    } else {
        memcpy(p, k_code, sizeof k_code);
        ok |= try_call("1. RWX", p);
        munmap(p, len);
    }

    // 2. RW then RX
    mvmz_log("execmem: 2. mmap RW + mprotect RX");
    p = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
    if (p == MAP_FAILED) {
        mvmz_log("execmem: 2. mmap RW failed");
    } else {
        memcpy(p, k_code, sizeof k_code);
        double t0 = mvmz_mono_ms();
        int rc = mprotect(p, len, PROT_READ | PROT_EXEC);
        double dt = mvmz_mono_ms() - t0;
        if (rc != 0) {
            mvmz_log("execmem: 2. mprotect RX failed");
        } else {
            mvmz_log("execmem: 2. mprotect RX ok (%.3f ms)", dt);
            ok |= try_call("2. RW->RX", p) << 1;
        }
        munmap(p, len);
    }

#ifdef MVMZ_PS4
    // 3. JIT shared memory
    mvmz_log("execmem: 3. sceKernelJitCreateSharedMemory");
    int fd_x = -1, fd_w = -1;
    int rc = sceKernelJitCreateSharedMemory(NULL, len, PROT_READ | PROT_WRITE | PROT_EXEC, &fd_x);
    if (rc != 0) {
        mvmz_log("execmem: 3. sceKernelJitCreateSharedMemory failed: 0x%08x", (unsigned)rc);
    } else {
        rc = sceKernelJitCreateAliasOfSharedMemory(fd_x, PROT_READ | PROT_WRITE, &fd_w);
        if (rc != 0) {
            mvmz_log("execmem: 3. sceKernelJitCreateAliasOfSharedMemory failed: 0x%08x", (unsigned)rc);
        } else {
            void *x = mmap(NULL, len, PROT_READ | PROT_EXEC, MAP_SHARED, fd_x, 0);
            void *w = mmap(NULL, len, PROT_READ | PROT_WRITE, MAP_SHARED, fd_w, 0);
            if (x == MAP_FAILED || w == MAP_FAILED) {
                mvmz_log("execmem: 3. mapping the views failed (exec %s, write %s)", x == MAP_FAILED ? "no" : "ok",
                         w == MAP_FAILED ? "no" : "ok");
            } else {
                memcpy(w, k_code, sizeof k_code);
                ok |= try_call("3. JIT shared memory", x) << 2;
            }
            if (x != MAP_FAILED)
                munmap(x, len);
            if (w != MAP_FAILED)
                munmap(w, len);
        }
    }
#endif
    mvmz_log("execmem: result: RWX %s, RW->RX %s, JIT shared memory %s", ok & 1 ? "yes" : "no", ok & 2 ? "yes" : "no",
#ifdef MVMZ_PS4
             ok & 4 ? "yes" : "no"
#else
             "n/a (PS4 only)"
#endif
    );
    return ok;
}
