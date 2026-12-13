#pragma once

#ifdef MVMZ_JS_JSC   // the JSC copy links next to the QuickJS one (the app with both engines)
#define mvmz_loop_init mvmz_jsc_loop_init
#define mvmz_loop_free mvmz_jsc_loop_free
#define mvmz_loop_run_tasks mvmz_jsc_loop_run_tasks
#define mvmz_loop_run_frame mvmz_jsc_loop_run_frame
#define mvmz_loop_microtasks mvmz_jsc_loop_microtasks
#define mvmz_loop_has_frame_callbacks mvmz_jsc_loop_has_frame_callbacks
#define mvmz_loop_next_due mvmz_jsc_loop_next_due
#define mvmz_loop_report_exception mvmz_jsc_loop_report_exception
#endif
#include "js/mvmz_js.h"

// The browser event loop, natively (docs/DESIGN.md 3.1). One JS thread. Per frame:
//   tasks (I/O completions in order, then due timers by due time and id), each followed by a
//   microtask checkpoint; then the animation frame callbacks (one batch, with the frame time),
//   then a checkpoint; then the frame is presented by the caller.
// Exceptions thrown by callbacks go to the error handler set from JS (window 'error' event), and
// the loop carries on, as a browser does.

// Installs setTimer/clearTimer/queueTask/requestFrame/cancelFrame/setErrorHandler on host.
// now: the performance.now() clock in ms (real or virtual).
void mvmz_loop_init(mjs_ctx *ctx, mjs_val host, double (*now)(void));
void mvmz_loop_free(mjs_ctx *ctx);

// Runs every task that is due at time now (ms, performance.now() clock), including tasks queued
// meanwhile, but not timers that became due because the tasks took time. Returns tasks run.
int mvmz_loop_run_tasks(mjs_ctx *ctx, double now);
// Runs the animation frame callbacks queued before this call. Returns how many ran.
int mvmz_loop_run_frame(mjs_ctx *ctx, double now);
// Microtask checkpoint: runs all pending promise jobs; exceptions go to the error handler.
void mvmz_loop_microtasks(mjs_ctx *ctx);

int mvmz_loop_has_frame_callbacks(void);
// Time of the next timer (ms), or a huge value; tasks queued count as due now.
double mvmz_loop_next_due(void);

// Reports an exception (the pending one in ctx) as uncaught: error handler, else the log.
void mvmz_loop_report_exception(mjs_ctx *ctx);
