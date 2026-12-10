#include "js/loop.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "host/jshost.h"
#include "host/log.h"

typedef struct {
    double due;
    double interval;   // < 0: one-shot
    int64_t id;
    JSValue fn;        // called with no arguments (JS wraps the arguments into a closure)
} Timer;

typedef struct {
    int64_t id;
    JSValue fn;
} Callback;

static Timer *g_timers;        // binary min-heap on (due, id)
static int g_ntimers, g_timers_cap;
static Callback *g_tasks;      // FIFO ring
static int g_task_head, g_ntasks, g_tasks_cap;
static Callback *g_frames;     // animation frame callbacks
static int g_nframes, g_frames_cap;
static int64_t g_seq;
static JSValue g_error_handler = JS_UNDEFINED;
static Callback *g_batch;      // the frame batch running now (cancelFrame reaches into it)
static int g_nbatch;
static double (*g_now)(void);

// ------------------------------------------------------------------ timer heap
static int timer_less(const Timer *a, const Timer *b)
{
    return a->due < b->due || (a->due == b->due && a->id < b->id);
}

static void heap_up(int i)
{
    while (i > 0) {
        int p = (i - 1) / 2;
        if (!timer_less(&g_timers[i], &g_timers[p]))
            break;
        Timer t = g_timers[i];
        g_timers[i] = g_timers[p];
        g_timers[p] = t;
        i = p;
    }
}

static void heap_down(int i)
{
    for (;;) {
        int l = 2 * i + 1, r = l + 1, m = i;
        if (l < g_ntimers && timer_less(&g_timers[l], &g_timers[m]))
            m = l;
        if (r < g_ntimers && timer_less(&g_timers[r], &g_timers[m]))
            m = r;
        if (m == i)
            return;
        Timer t = g_timers[i];
        g_timers[i] = g_timers[m];
        g_timers[m] = t;
        i = m;
    }
}

static void heap_push(Timer t)
{
    if (g_ntimers == g_timers_cap) {
        g_timers_cap = g_timers_cap ? g_timers_cap * 2 : 64;
        g_timers = realloc(g_timers, sizeof(Timer) * (size_t)g_timers_cap);
    }
    g_timers[g_ntimers] = t;
    heap_up(g_ntimers++);
}

static void heap_remove_at(int i)
{
    g_timers[i] = g_timers[--g_ntimers];
    if (i < g_ntimers) {
        heap_down(i);
        heap_up(i);
    }
}

// ------------------------------------------------------------------ errors
void mvmz_loop_report_exception(JSContext *ctx)
{
    JSValue ex = JS_GetException(ctx);
    if (JS_IsFunction(ctx, g_error_handler)) {
        JSValue r = JS_Call(ctx, g_error_handler, JS_UNDEFINED, 1, &ex);
        if (JS_IsException(r))
            mvmz_js_log_exception(ctx);   // the handler itself threw
        JS_FreeValue(ctx, r);
        JS_FreeValue(ctx, ex);
        return;
    }
    JS_Throw(ctx, ex);
    mvmz_js_log_exception(ctx);
}

void mvmz_loop_microtasks(JSContext *ctx)
{
    JSRuntime *rt = JS_GetRuntime(ctx);
    for (;;) {
        JSContext *jctx;
        int r = JS_ExecutePendingJob(rt, &jctx);
        if (r == 0)
            return;
        if (r < 0)
            mvmz_loop_report_exception(jctx);
    }
}

static void call_reporting(JSContext *ctx, JSValueConst fn, double arg, int with_arg)
{
    JSValue a = JS_NewFloat64(ctx, arg);
    JSValue r = JS_Call(ctx, fn, JS_UNDEFINED, with_arg, &a);
    if (JS_IsException(r))
        mvmz_loop_report_exception(ctx);
    JS_FreeValue(ctx, r);
    mvmz_loop_microtasks(ctx);
}

// ------------------------------------------------------------------ JS functions
// setTimer(fn, delayMs, repeat) -> id
static JSValue l_set_timer(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    if (argc < 1 || !JS_IsFunction(ctx, argv[0]))
        return JS_NewInt32(ctx, 0);
    double delay = 0;
    if (argc > 1)
        JS_ToFloat64(ctx, &delay, argv[1]);
    if (!(delay >= 0))   // NaN, negative
        delay = 0;
    Timer t;
    t.due = g_now() + (delay < 1 ? 1 : delay);
    t.interval = argc > 2 && JS_ToBool(ctx, argv[2]) ? (delay < 1 ? 1 : delay) : -1;
    t.id = ++g_seq;
    t.fn = JS_DupValue(ctx, argv[0]);
    heap_push(t);
    return JS_NewInt64(ctx, t.id);
}

static JSValue l_clear_timer(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    int64_t id = 0;
    if (argc < 1 || JS_ToInt64(ctx, &id, argv[0]) || id <= 0)
        return JS_UNDEFINED;
    for (int i = 0; i < g_ntimers; i++)
        if (g_timers[i].id == id) {
            JS_FreeValue(ctx, g_timers[i].fn);
            heap_remove_at(i);
            break;
        }
    return JS_UNDEFINED;
}

// queueTask(fn): runs fn as its own task, after the tasks already queued
static JSValue l_queue_task(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    if (argc < 1 || !JS_IsFunction(ctx, argv[0]))
        return JS_UNDEFINED;
    if (g_ntasks == g_tasks_cap) {
        int ncap = g_tasks_cap ? g_tasks_cap * 2 : 64;
        Callback *n = malloc(sizeof(Callback) * (size_t)ncap);
        for (int i = 0; i < g_ntasks; i++)
            n[i] = g_tasks[(g_task_head + i) % g_tasks_cap];
        free(g_tasks);
        g_tasks = n;
        g_tasks_cap = ncap;
        g_task_head = 0;
    }
    g_tasks[(g_task_head + g_ntasks++) % g_tasks_cap] = (Callback){0, JS_DupValue(ctx, argv[0])};
    return JS_UNDEFINED;
}

static JSValue l_request_frame(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    if (argc < 1 || !JS_IsFunction(ctx, argv[0]))
        return JS_ThrowTypeError(ctx, "requestAnimationFrame: callback is not a function");
    if (g_nframes == g_frames_cap) {
        g_frames_cap = g_frames_cap ? g_frames_cap * 2 : 16;
        g_frames = realloc(g_frames, sizeof(Callback) * (size_t)g_frames_cap);
    }
    g_frames[g_nframes++] = (Callback){++g_seq, JS_DupValue(ctx, argv[0])};
    return JS_NewInt64(ctx, g_seq);
}

static JSValue l_cancel_frame(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    int64_t id = 0;
    if (argc < 1 || JS_ToInt64(ctx, &id, argv[0]))
        return JS_UNDEFINED;
    // the slot stays (undefined) and is skipped when its batch runs
    for (int i = 0; i < g_nframes; i++)
        if (g_frames[i].id == id) {
            JS_FreeValue(ctx, g_frames[i].fn);
            g_frames[i].fn = JS_UNDEFINED;
        }
    for (int i = 0; i < g_nbatch; i++)
        if (g_batch[i].id == id) {
            JS_FreeValue(ctx, g_batch[i].fn);
            g_batch[i].fn = JS_UNDEFINED;
        }
    return JS_UNDEFINED;
}

static JSValue l_set_error_handler(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    JS_FreeValue(ctx, g_error_handler);
    g_error_handler = argc ? JS_DupValue(ctx, argv[0]) : JS_UNDEFINED;
    return JS_UNDEFINED;
}

void mvmz_loop_init(JSContext *ctx, JSValue host, double (*now)(void))
{
    g_seq = 0;
    g_now = now;
    JS_SetPropertyStr(ctx, host, "setTimer", JS_NewCFunction(ctx, l_set_timer, "setTimer", 3));
    JS_SetPropertyStr(ctx, host, "clearTimer", JS_NewCFunction(ctx, l_clear_timer, "clearTimer", 1));
    JS_SetPropertyStr(ctx, host, "queueTask", JS_NewCFunction(ctx, l_queue_task, "queueTask", 1));
    JS_SetPropertyStr(ctx, host, "requestFrame", JS_NewCFunction(ctx, l_request_frame, "requestFrame", 1));
    JS_SetPropertyStr(ctx, host, "cancelFrame", JS_NewCFunction(ctx, l_cancel_frame, "cancelFrame", 1));
    JS_SetPropertyStr(ctx, host, "setErrorHandler", JS_NewCFunction(ctx, l_set_error_handler, "setErrorHandler", 1));
}

void mvmz_loop_free(JSContext *ctx)
{
    for (int i = 0; i < g_ntimers; i++)
        JS_FreeValue(ctx, g_timers[i].fn);
    for (int i = 0; i < g_ntasks; i++)
        JS_FreeValue(ctx, g_tasks[(g_task_head + i) % g_tasks_cap].fn);
    for (int i = 0; i < g_nframes; i++)
        JS_FreeValue(ctx, g_frames[i].fn);
    JS_FreeValue(ctx, g_error_handler);
    g_error_handler = JS_UNDEFINED;
    free(g_timers);
    free(g_tasks);
    free(g_frames);
    g_timers = NULL;
    g_tasks = NULL;
    g_frames = NULL;
    g_ntimers = g_timers_cap = g_ntasks = g_tasks_cap = g_task_head = g_nframes = g_frames_cap = 0;
}

// ------------------------------------------------------------------ running
int mvmz_loop_run_tasks(JSContext *ctx, double now)
{
    int n = 0;
    for (;;) {
        if (g_ntasks) {
            Callback c = g_tasks[g_task_head];
            g_task_head = (g_task_head + 1) % g_tasks_cap;
            g_ntasks--;
            call_reporting(ctx, c.fn, 0, 0);
            JS_FreeValue(ctx, c.fn);
            n++;
            continue;
        }
        if (g_ntimers && g_timers[0].due <= now) {
            Timer t = g_timers[0];
            JSValue fn = JS_DupValue(ctx, t.fn);
            if (t.interval >= 0) {
                // next due from the scheduled time, never in the past (no burst after a stall)
                g_timers[0].due = t.due + t.interval > now ? t.due + t.interval : now + t.interval;
                heap_down(0);
            } else {
                JS_FreeValue(ctx, t.fn);
                heap_remove_at(0);
            }
            call_reporting(ctx, fn, 0, 0);
            JS_FreeValue(ctx, fn);
            n++;
            continue;
        }
        return n;
    }
}

int mvmz_loop_run_frame(JSContext *ctx, double now)
{
    int count = g_nframes;
    if (!count)
        return 0;
    // callbacks queued while running go to the next frame
    Callback *batch = malloc(sizeof(Callback) * (size_t)count);
    memcpy(batch, g_frames, sizeof(Callback) * (size_t)count);
    g_nframes = 0;
    g_batch = batch;
    g_nbatch = count;
    int ran = 0;
    for (int i = 0; i < count; i++) {
        if (JS_IsUndefined(batch[i].fn))
            continue;
        JSValue fn = batch[i].fn;
        batch[i].fn = JS_UNDEFINED;
        JSValue a = JS_NewFloat64(ctx, now);
        JSValue r = JS_Call(ctx, fn, JS_UNDEFINED, 1, &a);
        if (JS_IsException(r))
            mvmz_loop_report_exception(ctx);
        JS_FreeValue(ctx, r);
        JS_FreeValue(ctx, fn);
        ran++;
    }
    g_batch = NULL;
    g_nbatch = 0;
    free(batch);
    mvmz_loop_microtasks(ctx);
    return ran;
}

int mvmz_loop_has_frame_callbacks(void)
{
    return g_nframes > 0;
}

double mvmz_loop_next_due(void)
{
    if (g_ntasks)
        return 0;
    return g_ntimers ? g_timers[0].due : 1e300;
}
