// Sampling profiler (from the Phase 1/2 spike): charges JS time to script files (each plugin is one
// file) and to functions. The runtime samples each frame's JS when MVMZ_SAMPLE is set (PC); the
// test API's sampleReport(name) logs the table since the previous report. See sampler.c.
#pragma once
#include "js/mvmz_js.h"

#ifdef MVMZ_JS_JSC
// QuickJS only (it samples from QuickJS's interrupt handler). JSC has its own sampling profiler
// (JSC_useSamplingProfiler); here the calls do nothing.
static inline int sampler_install(mjs_ctx *ctx) { (void)ctx; return 0; }
static inline void sampler_begin(void) {}
static inline void sampler_end(void) {}
static inline void sampler_report(const char *phase, int frames) { (void)phase, (void)frames; }
static inline void sampler_uninstall(void) {}
#else
// Installs the profiler on ctx if the environment variable MVMZ_SAMPLE is set (its value is
// the sampling interval in ms, default 0.5). Returns 1 if installed.
int sampler_install(mjs_ctx *ctx);
// Sampling runs only between sampler_begin and sampler_end (the measured part of a frame).
void sampler_begin(void);
void sampler_end(void);
// Logs the per-file and per-function table of the phase that ends, then starts a new one.
void sampler_report(const char *phase, int frames);
void sampler_uninstall(void);
#endif
