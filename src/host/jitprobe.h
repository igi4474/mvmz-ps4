// Can this process run JIT code? (src/host/jitprobe.c)
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef MVMZ_HOST_JITPROBE_H
#define MVMZ_HOST_JITPROBE_H

#define MVMZ_JIT_MARKER_RUNNING "jit-probe.running"   // exists only while the probe's call runs
#define MVMZ_JIT_MARKER_FAILED "jit-probe.failed"     // the probe failed once: no JIT until a retry

enum {
    MVMZ_JIT_REFUSED = 0,        // the probe ran (or could not run safely) and there is no JIT
    MVMZ_JIT_PASSED = 1,         // code written to RWX memory runs
    MVMZ_JIT_FAILED_NOW = 2,     // the probe's call ended the previous run (marker found): no JIT from now on
    MVMZ_JIT_FAILED_BEFORE = 3,  // failed on an earlier start: no JIT, not probed again
};

// Probes once, with its marker files in dir. Only MVMZ_JIT_PASSED means the JIT may run.
int mvmz_jit_probe(const char *dir);
// Without probing: MVMZ_JIT_FAILED_BEFORE if the failed marker is there, else MVMZ_JIT_PASSED.
int mvmz_jit_probe_state(const char *dir);
// "Retry JIT check": removes both markers; the next start probes again. 0 when none is left.
int mvmz_jit_probe_reset(const char *dir);
// Tests only: called on the probing thread inside the probe's window (handlers installed, marker
// on disk), just before the call.
extern void (*mvmz_jit_probe_test_hook)(void);

#endif
