#pragma once
#include "quickjs.h"

// Runtime/context creation with the runtime-wide settings (clock hook, stack size, memory).
JSRuntime *mvmz_js_new_runtime(void);
JSContext *mvmz_js_new_context(JSRuntime *rt);   // + console.log/warn/error, print

// Evaluates a script (global scope). Returns 0 on success; logs the exception otherwise.
int mvmz_js_eval(JSContext *ctx, const char *src, size_t len, const char *filename);
int mvmz_js_eval_file(JSContext *ctx, const char *path);
// Runs all pending promise jobs. Returns the number run, or -1 after logging an exception.
int mvmz_js_run_jobs(JSRuntime *rt);
void mvmz_js_log_exception(JSContext *ctx);
