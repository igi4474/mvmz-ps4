#pragma once
#include "quickjs.h"

// The browser event loop, natively (docs/DESIGN.md 3.1). One JS thread. Per frame:
//   tasks (I/O completions in order, then due timers by due time and id), each followed by a
//   microtask checkpoint; then the animation frame callbacks (one batch, with the frame time),
//   then a checkpoint; then the frame is presented by the caller.
// Exceptions thrown by callbacks go to the error handler set from JS (window 'error' event), and
// the loop carries on, as a browser does.

// Installs setTimer/clearTimer/queueTask/requestFrame/cancelFrame/setErrorHandler on host.
// now: the performance.now() clock in ms (real or virtual).
void mvmz_loop_init(JSContext *ctx, JSValue host, double (*now)(void));
void mvmz_loop_free(JSContext *ctx);

// Runs every task that is due at time now (ms, performance.now() clock), including tasks queued
// meanwhile, but not timers that became due because the tasks took time. Returns tasks run.
int mvmz_loop_run_tasks(JSContext *ctx, double now);
// Runs the animation frame callbacks queued before this call. Returns how many ran.
int mvmz_loop_run_frame(JSContext *ctx, double now);
// Microtask checkpoint: runs all pending promise jobs; exceptions go to the error handler.
void mvmz_loop_microtasks(JSContext *ctx);

int mvmz_loop_has_frame_callbacks(void);
// Time of the next timer (ms), or a huge value; tasks queued count as due now.
double mvmz_loop_next_due(void);

// Reports an exception (the pending one in ctx) as uncaught: error handler, else the log.
void mvmz_loop_report_exception(JSContext *ctx);
