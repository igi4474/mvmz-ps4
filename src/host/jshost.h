#pragma once
#include "js/mvmz_js.h"

#ifdef MVMZ_JS_JSC   // the JSC copy links next to the QuickJS one (JSC trial)
#define mvmz_js_new_engine mvmz_jsc_new_engine
#define mvmz_js_log_exception mvmz_jsc_log_exception
#define mvmz_js_eval mvmz_jsc_eval
#define mvmz_js_eval_file mvmz_jsc_eval_file
#endif

// A new engine with the runtime-wide settings (clock for Date, QuickJS stack limit) and
// console.log/info/debug/warn/error and print.
mjs_ctx *mvmz_js_new_engine(void);
// Evaluates a script (global scope). Returns 0 on success; logs the exception otherwise.
int mvmz_js_eval(mjs_ctx *ctx, const char *src, size_t len, const char *filename);
int mvmz_js_eval_file(mjs_ctx *ctx, const char *path);
// Logs the pending exception (message and stack) and clears it.
void mvmz_js_log_exception(mjs_ctx *ctx);

#ifndef MVMZ_JS_JSC
// QuickJS only (spike tools): runtime and context separately; runs all pending promise jobs
// (returns the number run, or -1 after logging an exception).
JSRuntime *mvmz_js_new_runtime(void);
JSContext *mvmz_js_new_context(JSRuntime *rt);
int mvmz_js_run_jobs(JSRuntime *rt);
#endif
