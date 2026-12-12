// Sampling profiler (from the Phase 1/2 spike): charges JS time to script files (each plugin is one
// file) and to functions. The runtime samples each frame's JS when MVMZ_SAMPLE is set (PC); the
// test API's sampleReport(name) logs the table since the previous report. See sampler.c.
#pragma once
#include "quickjs.h"

// Installs the profiler on rt/ctx if the environment variable MVMZ_SAMPLE is set (its value is
// the sampling interval in ms, default 0.5). Returns 1 if installed.
int sampler_install(JSRuntime *rt, JSContext *ctx);
// Sampling runs only between sampler_begin and sampler_end (the measured part of a frame).
void sampler_begin(void);
void sampler_end(void);
// Logs the per-file and per-function table of the phase that ends, then starts a new one.
void sampler_report(const char *phase, int frames);
void sampler_uninstall(JSRuntime *rt);
