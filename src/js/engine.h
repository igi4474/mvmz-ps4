#pragma once
// The JS engines a binary holds. The PS4 app is built with QuickJS alone, or with both QuickJS and
// JavaScriptCore (scripts/build-ps4.sh --jsc): it then runs JSC when JSC's JIT can work and
// QuickJS otherwise (src/platform/ps4/jitprobe.c), or what the settings ask. runtime.c and the
// bindings are compiled once per engine; the platform code calls the chosen copy through this
// table. Each table is defined by engine.c, compiled with each engine.
#include "js/runtime.h"

typedef struct {
    const char *name;   // "QuickJS", "JavaScriptCore"
    int (*run)(const MvmzRuntimeConfig *cfg, const MvmzPlatform *pf);
    void (*pause_clock)(double ms);
    void (*set_max_updates)(int n);
    void (*set_gc_policy)(int policy);
    void (*audio_set_device)(int on);
    void (*webgl_present_ex)(int screen_w, int screen_h, int scaling, void (*overlay)(void *ud), void *ud);
    unsigned (*webgl_shown_frame)(int *w, int *h);
    void (*webgl_set_time)(int on);
    void (*webgl_set_upload_log)(double kb);
    // JSC: initializes the engine and says whether its JIT is on (NULL for QuickJS, no JIT)
    int (*jit_available)(void);
} MvmzEngine;

extern const MvmzEngine mvmz_engine_quickjs;
extern const MvmzEngine mvmz_engine_jsc;   // binaries built with JSC only
