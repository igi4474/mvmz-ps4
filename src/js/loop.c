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
    mjs_val fn;        // kept (mjs_keep); called with no arguments (JS wraps the arguments into a closure)
} Timer;

typedef struct {
    int64_t id;
    mjs_val fn;
} Callback;

static Timer *g_timers;        // binary min-heap on (due, id)
static int g_ntimers, g_timers_cap;
static Callback *g_tasks;      // FIFO ring
static int g_task_head, g_ntasks, g_tasks_cap;
static Callback *g_frames;     // animation frame callbacks
static int g_nframes, g_frames_cap;
static int64_t g_seq;
static mjs_val g_error_handler = MJS_UNDEFINED;   // kept (mjs_keep)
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
void mvmz_loop_report_exception(mjs_ctx *ctx)
{
    mjs_val ex = mjs_get_exception(ctx);
    if (mjs_is_function(ctx, g_error_handler)) {
        mjs_val r = mjs_call(ctx, g_error_handler, MJS_UNDEFINED, 1, &ex);
        if (mjs_is_exception(r))
            mvmz_js_log_exception(ctx);   // the handler itself threw
        mjs_free(ctx, r);
        mjs_free(ctx, ex);
        return;
    }
    mjs_throw(ctx, ex);
    mvmz_js_log_exception(ctx);
}

void mvmz_loop_microtasks(mjs_ctx *ctx)
{
    for (;;) {
        int r = mjs_run_pending_job(ctx);
        if (r == 0)
            return;
        if (r < 0)
            mvmz_loop_report_exception(ctx);
    }
}

static void call_reporting(mjs_ctx *ctx, mjs_val fn, double arg, int with_arg)
{
    mjs_val a = mjs_new_float64(ctx, arg);
    mjs_val r = mjs_call(ctx, fn, MJS_UNDEFINED, with_arg, &a);
    if (mjs_is_exception(r))
        mvmz_loop_report_exception(ctx);
    mjs_free(ctx, r);
    mvmz_loop_microtasks(ctx);
}

// ------------------------------------------------------------------ JS functions
// setTimer(fn, delayMs, repeat) -> id
MJS_FN(l_set_timer)
{
    if (argc < 1 || !mjs_is_function(ctx, argv[0]))
        return mjs_new_int32(ctx, 0);
    double delay = 0;
    if (argc > 1)
        mjs_to_float64(ctx, &delay, argv[1]);
    if (!(delay >= 0))   // NaN, negative
        delay = 0;
    Timer t;
    t.due = g_now() + (delay < 1 ? 1 : delay);
    t.interval = argc > 2 && mjs_to_bool(ctx, argv[2]) ? (delay < 1 ? 1 : delay) : -1;
    t.id = ++g_seq;
    t.fn = mjs_keep(ctx, argv[0]);
    heap_push(t);
    return mjs_new_int64(ctx, t.id);
}

MJS_FN(l_clear_timer)
{
    int64_t id = 0;
    if (argc < 1 || mjs_to_int64(ctx, &id, argv[0]) || id <= 0)
        return MJS_UNDEFINED;
    for (int i = 0; i < g_ntimers; i++)
        if (g_timers[i].id == id) {
            mjs_unkeep(ctx, g_timers[i].fn);
            heap_remove_at(i);
            break;
        }
    return MJS_UNDEFINED;
}

// queueTask(fn): runs fn as its own task, after the tasks already queued
MJS_FN(l_queue_task)
{
    if (argc < 1 || !mjs_is_function(ctx, argv[0]))
        return MJS_UNDEFINED;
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
    g_tasks[(g_task_head + g_ntasks++) % g_tasks_cap] = (Callback){0, mjs_keep(ctx, argv[0])};
    return MJS_UNDEFINED;
}

MJS_FN(l_request_frame)
{
    if (argc < 1 || !mjs_is_function(ctx, argv[0]))
        return mjs_throw_type_error(ctx, "requestAnimationFrame: callback is not a function");
    if (g_nframes == g_frames_cap) {
        g_frames_cap = g_frames_cap ? g_frames_cap * 2 : 16;
        g_frames = realloc(g_frames, sizeof(Callback) * (size_t)g_frames_cap);
    }
    g_frames[g_nframes++] = (Callback){++g_seq, mjs_keep(ctx, argv[0])};
    return mjs_new_int64(ctx, g_seq);
}

MJS_FN(l_cancel_frame)
{
    int64_t id = 0;
    if (argc < 1 || mjs_to_int64(ctx, &id, argv[0]))
        return MJS_UNDEFINED;
    // the slot stays (undefined) and is skipped when its batch runs
    for (int i = 0; i < g_nframes; i++)
        if (g_frames[i].id == id) {
            mjs_unkeep(ctx, g_frames[i].fn);
            g_frames[i].fn = MJS_UNDEFINED;
        }
    for (int i = 0; i < g_nbatch; i++)
        if (g_batch[i].id == id) {
            mjs_unkeep(ctx, g_batch[i].fn);
            g_batch[i].fn = MJS_UNDEFINED;
        }
    return MJS_UNDEFINED;
}

MJS_FN(l_set_error_handler)
{
    mjs_unkeep(ctx, g_error_handler);
    g_error_handler = argc ? mjs_keep(ctx, argv[0]) : MJS_UNDEFINED;
    return MJS_UNDEFINED;
}

void mvmz_loop_init(mjs_ctx *ctx, mjs_val host, double (*now)(void))
{
    g_seq = 0;
    g_now = now;
    mjs_set_property_str(ctx, host, "setTimer", mjs_new_function(ctx, l_set_timer, "setTimer", 3));
    mjs_set_property_str(ctx, host, "clearTimer", mjs_new_function(ctx, l_clear_timer, "clearTimer", 1));
    mjs_set_property_str(ctx, host, "queueTask", mjs_new_function(ctx, l_queue_task, "queueTask", 1));
    mjs_set_property_str(ctx, host, "requestFrame", mjs_new_function(ctx, l_request_frame, "requestFrame", 1));
    mjs_set_property_str(ctx, host, "cancelFrame", mjs_new_function(ctx, l_cancel_frame, "cancelFrame", 1));
    mjs_set_property_str(ctx, host, "setErrorHandler", mjs_new_function(ctx, l_set_error_handler, "setErrorHandler", 1));
}

void mvmz_loop_free(mjs_ctx *ctx)
{
    for (int i = 0; i < g_ntimers; i++)
        mjs_unkeep(ctx, g_timers[i].fn);
    for (int i = 0; i < g_ntasks; i++)
        mjs_unkeep(ctx, g_tasks[(g_task_head + i) % g_tasks_cap].fn);
    for (int i = 0; i < g_nframes; i++)
        mjs_unkeep(ctx, g_frames[i].fn);
    mjs_unkeep(ctx, g_error_handler);
    g_error_handler = MJS_UNDEFINED;
    free(g_timers);
    free(g_tasks);
    free(g_frames);
    g_timers = NULL;
    g_tasks = NULL;
    g_frames = NULL;
    g_ntimers = g_timers_cap = g_ntasks = g_tasks_cap = g_task_head = g_nframes = g_frames_cap = 0;
}

// ------------------------------------------------------------------ running
int mvmz_loop_run_tasks(mjs_ctx *ctx, double now)
{
    int n = 0;
    for (;;) {
        if (g_ntasks) {
            Callback c = g_tasks[g_task_head];
            g_task_head = (g_task_head + 1) % g_tasks_cap;
            g_ntasks--;
            call_reporting(ctx, c.fn, 0, 0);
            mjs_unkeep(ctx, c.fn);
            n++;
            continue;
        }
        if (g_ntimers && g_timers[0].due <= now) {
            Timer t = g_timers[0];
            mjs_val fn = mjs_keep(ctx, t.fn);
            if (t.interval >= 0) {
                // next due from the scheduled time, never in the past (no burst after a stall)
                g_timers[0].due = t.due + t.interval > now ? t.due + t.interval : now + t.interval;
                heap_down(0);
            } else {
                mjs_unkeep(ctx, t.fn);
                heap_remove_at(0);
            }
            call_reporting(ctx, fn, 0, 0);
            mjs_unkeep(ctx, fn);
            n++;
            continue;
        }
        return n;
    }
}

int mvmz_loop_run_frame(mjs_ctx *ctx, double now)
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
        if (mjs_is_undefined(batch[i].fn))
            continue;
        mjs_val fn = batch[i].fn;
        batch[i].fn = MJS_UNDEFINED;
        mjs_val a = mjs_new_float64(ctx, now);
        mjs_val r = mjs_call(ctx, fn, MJS_UNDEFINED, 1, &a);
        if (mjs_is_exception(r))
            mvmz_loop_report_exception(ctx);
        mjs_free(ctx, r);
        mjs_unkeep(ctx, fn);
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
