#pragma once
#include "js/mvmz_js.h"

#ifdef MVMZ_JS_JSC   // JSC: the runtime host comes with the app's port to JSC (docs/JSC-STUDY.md §14.4)
#define mvmz_js_log_exception mvmz_jsc_log_exception
#else
// Runtime/context creation with the runtime-wide settings (clock hook, stack size, memory).
JSRuntime *mvmz_js_new_runtime(void);
JSContext *mvmz_js_new_context(JSRuntime *rt);   // + console.log/warn/error, print

// Evaluates a script (global scope). Returns 0 on success; logs the exception otherwise.
int mvmz_js_eval(JSContext *ctx, const char *src, size_t len, const char *filename);
int mvmz_js_eval_file(JSContext *ctx, const char *path);
// Runs all pending promise jobs. Returns the number run, or -1 after logging an exception.
int mvmz_js_run_jobs(JSRuntime *rt);
#endif
// Logs the pending exception (message and stack) and clears it.
void mvmz_js_log_exception(mjs_ctx *ctx);
