// Phase 1 spike: "headless" MV/MZ. Runs a game's real scripts (core, plugins, its own pixi.js) in
// QuickJS on stub browser objects (spike/headless/*.js): null WebGL, no-op Canvas 2D, fake Web
// Audio. Measures the JS time of every frame, per scenario phase (boot, title, map, menu, battle).
//
// Time is virtual: every frame advances performance.now()/Date.now() by exactly 1/60 s, so the game
// logic runs one update per frame no matter how long a frame really takes. File loads complete
// in the frame they are requested (their parse/eval cost lands in that frame).
//
//   headless <game dir (the one with index.html)> <harness dir (spike/headless)> [max frames]
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#include "host/clock.h"
#include "js/sampler.h"
#include "js/strres.h"
#include "host/fileio.h"
#include "host/jshost.h"
#include "host/log.h"
#include "spike/headless.h"
#include "spike/fullframe.h"

#define FRAME_MS (1000.0 / 60.0)

static char g_game_dir[1024];
static char g_harness_dir[1024];
static double g_vnow;               // virtual performance.now(), ms
static double g_check_ms;           // time spent in real shader compiles, excluded from frames
static int64_t g_date_anchor;       // real time at startup, ms since 1970
static int g_exit_requested = -1;

// ------------------------------------------------------------------ per-phase frame statistics
typedef struct {
    char name[64];
    double *ms;
    int n, cap;
} Phase;

static Phase g_phase, g_gpu, g_frame;   // render mode: g_gpu = present (blit + swap), g_frame = start-to-start
static double g_total_script_ms;
static int (*g_program_check)(const char *vs, const char *fs);
static const HeadlessRenderer *g_renderer;
static int g_shot_seq;
static char g_shot_tag[32];

void headless_set_shot_tag(const char *tag)
{
    snprintf(g_shot_tag, sizeof g_shot_tag, "%s", tag ? tag : "");
}

void headless_set_program_check(int (*fn)(const char *vs, const char *fs))
{
    g_program_check = fn;
}

void headless_set_renderer(const HeadlessRenderer *r)
{
    g_renderer = r;
}

static int cmp_double(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y;
}

static void phase_flush_one(Phase *p, const char *tag)
{
    if (p->n > 0) {
        double sum = 0;
        int over16 = 0, over33 = 0;
        for (int i = 0; i < p->n; i++) {
            sum += p->ms[i];
            over16 += p->ms[i] > FRAME_MS;
            over33 += p->ms[i] > 2 * FRAME_MS;
        }
        qsort(p->ms, (size_t)p->n, sizeof(double), cmp_double);
#define PCT(q) p->ms[(int)((p->n - 1) * (q))]
        mvmz_log("%s %-14s frames %5d  mean %6.2f  p50 %6.2f  p90 %6.2f  p99 %7.2f  max %7.2f ms"
                 "  >16.7ms %d  >33.3ms %d",
                 tag, p->name, p->n, sum / p->n, PCT(0.5), PCT(0.9), PCT(0.99), p->ms[p->n - 1], over16, over33);
#undef PCT
    }
    p->n = 0;
}

static void phase_flush(void)
{
    phase_flush_one(&g_phase, "PHASE");
    phase_flush_one(&g_gpu, "PRESNT");
    phase_flush_one(&g_frame, "FRAME");
}

static void phase_add(Phase *p, double ms)
{
    if (p->n == p->cap) {
        p->cap = p->cap ? p->cap * 2 : 1024;
        p->ms = realloc(p->ms, sizeof(double) * (size_t)p->cap);
    }
    p->ms[p->n++] = ms;
}

// ------------------------------------------------------------------ paths
// Game files are looked up case-insensitively (Windows-made games: `Fonts/` vs `fonts/`).
static int resolve_ci(const char *base, const char *rel, char *out, size_t outsz)
{
    snprintf(out, outsz, "%s/%s", base, rel);
    if (mvmz_file_exists(out))
        return 1;
    char cur[1024];
    snprintf(cur, sizeof cur, "%s", base);
    const char *p = rel;
    while (*p) {
        while (*p == '/')
            p++;
        const char *e = strchr(p, '/');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        if (!len)
            break;
        char comp[256];
        if (len >= sizeof comp)
            return 0;
        memcpy(comp, p, len);
        comp[len] = 0;
        char next[1024];
        snprintf(next, sizeof next, "%s/%s", cur, comp);
        if (!mvmz_file_exists(next)) {
            DIR *d = opendir(cur);
            if (!d)
                return 0;
            struct dirent *de;
            int found = 0;
            while ((de = readdir(d))) {
                if (!strcasecmp(de->d_name, comp)) {
                    snprintf(next, sizeof next, "%s/%s", cur, de->d_name);
                    found = 1;
                    break;
                }
            }
            closedir(d);
            if (!found)
                return 0;
        }
        snprintf(cur, sizeof cur, "%s", next);
        p += len;
    }
    snprintf(out, outsz, "%s", cur);
    return mvmz_file_exists(out) == 1;
}

// ------------------------------------------------------------------ __host functions
static int64_t headless_date_now(void)
{
    return g_date_anchor + (int64_t)g_vnow;
}

static JSValue h_now(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    return JS_NewFloat64(ctx, g_vnow);
}

static JSValue h_real_now(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    return JS_NewFloat64(ctx, mvmz_mono_ms());
}

static JSValue h_log(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    const char *s = argc ? JS_ToCString(ctx, argv[0]) : NULL;
    if (s) {
        mvmz_log("%s", s);
        JS_FreeCString(ctx, s);
    }
    return JS_UNDEFINED;
}

// read(relPath, mode): mode "text" -> string, "bin" -> ArrayBuffer, number n -> ArrayBuffer of
// the first n bytes. null if missing. relPath is relative to the game folder.
static JSValue h_read(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    const char *rel = argc > 0 ? JS_ToCString(ctx, argv[0]) : NULL;
    if (!rel)
        return JS_EXCEPTION;
    char path[1024];
    int ok = resolve_ci(g_game_dir, rel, path, sizeof path);
    JS_FreeCString(ctx, rel);
    if (!ok)
        return JS_NULL;
    int32_t head = 0;
    int text = 0;
    if (argc > 1 && JS_IsNumber(argv[1])) {
        JS_ToInt32(ctx, &head, argv[1]);
    } else if (argc > 1) {
        const char *m = JS_ToCString(ctx, argv[1]);
        text = m && !strcmp(m, "text");
        JS_FreeCString(ctx, m);
    }
    if (head > 0) {
        FILE *f = fopen(path, "rb");
        if (!f)
            return JS_NULL;
        uint8_t buf[4096];
        size_t n = fread(buf, 1, head < (int32_t)sizeof buf ? (size_t)head : sizeof buf, f);
        fclose(f);
        return JS_NewArrayBufferCopy(ctx, buf, n);
    }
    size_t len;
    uint8_t *data = mvmz_read_file(path, &len);
    if (!data)
        return JS_NULL;
    JSValue v = text ? JS_NewStringLen(ctx, (const char *)data, len) : JS_NewArrayBufferCopy(ctx, data, len);
    free(data);
    return v;
}

// evalFile(relPath, fromHarness): evaluates a script in the global scope and logs its time.
// Returns true on success; on a JS exception, logs it and returns false (like a browser, which
// reports the error and keeps going).
static JSValue h_eval_file(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    const char *rel = argc > 0 ? JS_ToCString(ctx, argv[0]) : NULL;
    if (!rel)
        return JS_EXCEPTION;
    int harness = argc > 1 && JS_ToBool(ctx, argv[1]);
    char path[1024];
    int ok = harness ? (snprintf(path, sizeof path, "%s/%s", g_harness_dir, rel), mvmz_file_exists(path) == 1)
                     : resolve_ci(g_game_dir, rel, path, sizeof path);
    if (!ok) {
        mvmz_log("script not found: %s", rel);
        JS_FreeCString(ctx, rel);
        return JS_FALSE;
    }
    size_t len;
    uint8_t *src = mvmz_read_file(path, &len);
    if (!src) {
        JS_FreeCString(ctx, rel);
        return JS_FALSE;
    }
    // obfuscator.io string arrays resolved in memory (default on; MVMZ_STRRES=0 = off, standing in
    // for the per-game menu toggle until the menu exists)
    const char *sr_env = getenv("MVMZ_STRRES");
    if (!harness && !(sr_env && !strcmp(sr_env, "0"))) {
        MvmzStrresInfo si;
        size_t rlen = 0;
        char *res = mvmz_strres_resolve((const char *)src, len, &rlen, &si);
        if (res) {
            mvmz_log("strres: %s: %d calls resolved (decoder %s, %d names) in %.1f ms", rel, si.resolved, si.decoder,
                     si.aliases, si.ms);
            free(src);
            src = (uint8_t *)res;
            len = rlen;
        } else if (si.found) {
            mvmz_log("strres: %s: kept as is: %s (%.1f ms)", rel, si.why, si.ms);
        }
    }
    double t0 = mvmz_mono_ms();
    JSValue fn = JS_Eval(ctx, (const char *)src, len, rel, JS_EVAL_TYPE_GLOBAL | JS_EVAL_FLAG_COMPILE_ONLY);
    double t1 = mvmz_mono_ms();
    free(src);
    int r = 0;
    if (JS_IsException(fn)) {
        mvmz_js_log_exception(ctx);
        r = -1;
    } else {
        JSValue v = JS_EvalFunction(ctx, fn);
        if (JS_IsException(v)) {
            mvmz_js_log_exception(ctx);
            r = -1;
        }
        JS_FreeValue(ctx, v);
    }
    double t2 = mvmz_mono_ms();
    if (!harness) {
        g_total_script_ms += t2 - t0;
        mvmz_log("SCRIPT %-48s %8zu bytes  compile %7.2f ms  run %7.2f ms%s", rel, len, t1 - t0, t2 - t1,
                 r ? "  (error)" : "");
    }
    JS_FreeCString(ctx, rel);
    return JS_NewBool(ctx, r == 0);
}

static void take_shot(const char *tag)
{
    if (!g_renderer || !g_renderer->shot_dir)
        return;
    const char *base = strrchr(g_game_dir, '/');
    base = base ? base + 1 : g_game_dir;
    if (!strcmp(base, "www")) {   // <game>/www: name it after the game folder
        static char name[256];
        size_t n = (size_t)(base - 1 - g_game_dir);
        const char *s = g_game_dir;
        for (size_t i = 0; i < n; i++)
            if (g_game_dir[i] == '/')
                s = g_game_dir + i + 1;
        snprintf(name, sizeof name, "%.*s", (int)(g_game_dir + n - s), s);
        base = name;
    }
    char path[1400];
    snprintf(path, sizeof path, "%s/%s%s%s-%02d-%s.png", g_renderer->shot_dir, base, g_shot_tag[0] ? "-" : "",
             g_shot_tag, ++g_shot_seq, tag);
    g_renderer->shot(path);
}

// shot(tag): screenshot of the current frame (render mode with a screenshot folder)
static JSValue h_shot(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    const char *s = argc ? JS_ToCString(ctx, argv[0]) : NULL;
    take_shot(s ? s : "shot");
    JS_FreeCString(ctx, s);
    return JS_UNDEFINED;
}

static JSValue h_phase(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    take_shot(g_phase.name);   // the last frame of the phase that ends here
    sampler_report(g_phase.name, g_phase.n);
    phase_flush();
    const char *s = argc ? JS_ToCString(ctx, argv[0]) : NULL;
    snprintf(g_phase.name, sizeof g_phase.name, "%s", s ? s : "?");
    snprintf(g_gpu.name, sizeof g_gpu.name, "%s", s ? s : "?");
    snprintf(g_frame.name, sizeof g_frame.name, "%s", s ? s : "?");
    if (s)
        JS_FreeCString(ctx, s);
    return JS_UNDEFINED;
}

// checkProgram(vs, fs): compile + link with the real GL (glprobe), outside the frame time.
static JSValue h_check_program(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    if (argc < 2 || !g_program_check)
        return JS_UNDEFINED;
    const char *vs = JS_ToCString(ctx, argv[0]);
    const char *fs = JS_ToCString(ctx, argv[1]);
    int ok = 0;
    if (vs && fs) {
        double t0 = mvmz_mono_ms();
        ok = g_program_check(vs, fs);
        g_check_ms += mvmz_mono_ms() - t0;
    }
    JS_FreeCString(ctx, vs);
    JS_FreeCString(ctx, fs);
    return JS_NewBool(ctx, ok);
}

static JSValue h_exit(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    int32_t code = 0;
    if (argc)
        JS_ToInt32(ctx, &code, argv[0]);
    g_exit_requested = code;
    return JS_UNDEFINED;
}

#ifndef MVMZ_QJS_BELLARD
typedef bool mvmz_js_bool;
#endif
static void promise_rejection_tracker(JSContext *ctx, JSValueConst promise, JSValueConst reason,
                                      mvmz_js_bool is_handled, void *opaque)
{
    if (is_handled)
        return;
    const char *msg = JS_ToCString(ctx, reason);
    JSValue st = JS_IsError(reason) ? JS_GetPropertyStr(ctx, reason, "stack") : JS_UNDEFINED;
    const char *stack = JS_IsUndefined(st) ? NULL : JS_ToCString(ctx, st);
    mvmz_log("[unhandled rejection] %s%s%s", msg ? msg : "?", stack ? "\n" : "", stack ? stack : "");
    if (stack)
        JS_FreeCString(ctx, stack);
    if (msg)
        JS_FreeCString(ctx, msg);
    JS_FreeValue(ctx, st);
}

// Calls globalThis.__loop[name](arg). Returns the result as an int (exceptions logged, -1).
static int call_loop(JSContext *ctx, JSValueConst loop, const char *name, double arg)
{
    JSValue fn = JS_GetPropertyStr(ctx, loop, name);
    JSValue a = JS_NewFloat64(ctx, arg);
    JSValue r = JS_Call(ctx, fn, loop, 1, &a);
    JS_FreeValue(ctx, fn);
    int out = 0;
    if (JS_IsException(r)) {
        mvmz_js_log_exception(ctx);
        out = -1;
    } else {
        int32_t v = 0;
        JS_ToInt32(ctx, &v, r);
        out = v;
    }
    JS_FreeValue(ctx, r);
    return out;
}

// benchFrame(phase, update ms, render ms, measured): mz-bench's phase frames (spike/fullframe.c)
static JSValue h_bench_frame(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    const char *phase = JS_ToCString(ctx, argv[0]);
    double u = 0, r = 0;
    int measured = 1;
    JS_ToFloat64(ctx, &u, argv[1]);
    JS_ToFloat64(ctx, &r, argv[2]);
    if (argc > 3)
        JS_ToInt32(ctx, &measured, argv[3]);
    if (fullframe_bench(phase ? phase : "?", u, r, measured))
        take_shot(phase ? phase : "bench");   // the first measured frame (same frame on every engine)
    JS_FreeCString(ctx, phase);
    return JS_UNDEFINED;
}

int headless_run(const char *game_dir, const char *harness_dir, int max_frames)
{
    fullframe_reset();
    snprintf(g_game_dir, sizeof g_game_dir, "%s", game_dir);
    g_exit_requested = -1;            // per-run state (the spike app runs several games)
    g_total_script_ms = 0;
    g_phase.n = 0;
    g_gpu.n = 0;
    g_frame.n = 0;
    g_shot_seq = 0;
    snprintf(g_harness_dir, sizeof g_harness_dir, "%s", harness_dir);
    if (max_frames <= 0)
        max_frames = 20000;

    JSRuntime *rt = mvmz_js_new_runtime();          // anchors the real clock
    g_date_anchor = mvmz_date_now_ms();
    g_vnow = 1000.0;
    JS_SetDateNowFunc(headless_date_now);
    JS_SetHostPromiseRejectionTracker(rt, promise_rejection_tracker, NULL);
    JSContext *ctx = mvmz_js_new_context(rt);
    mvmz_log("headless: QuickJS %s, game %s", JS_GetVersion(), game_dir);

    JSValue global = JS_GetGlobalObject(ctx);
    JSValue host = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, host, "now", JS_NewCFunction(ctx, h_now, "now", 0));
    JS_SetPropertyStr(ctx, host, "realNow", JS_NewCFunction(ctx, h_real_now, "realNow", 0));
    JS_SetPropertyStr(ctx, host, "log", JS_NewCFunction(ctx, h_log, "log", 1));
    JS_SetPropertyStr(ctx, host, "read", JS_NewCFunction(ctx, h_read, "read", 2));
    JS_SetPropertyStr(ctx, host, "evalFile", JS_NewCFunction(ctx, h_eval_file, "evalFile", 2));
    JS_SetPropertyStr(ctx, host, "phase", JS_NewCFunction(ctx, h_phase, "phase", 1));
    JS_SetPropertyStr(ctx, host, "exit", JS_NewCFunction(ctx, h_exit, "exit", 1));
    JS_SetPropertyStr(ctx, host, "shot", JS_NewCFunction(ctx, h_shot, "shot", 1));
    JS_SetPropertyStr(ctx, host, "benchFrame", JS_NewCFunction(ctx, h_bench_frame, "benchFrame", 4));
    if (getenv("MVMZ_BENCH_CFG"))
        JS_SetPropertyStr(ctx, host, "benchCfg", JS_NewString(ctx, getenv("MVMZ_BENCH_CFG")));
    if (g_program_check && !g_renderer)
        JS_SetPropertyStr(ctx, host, "checkProgram", JS_NewCFunction(ctx, h_check_program, "checkProgram", 2));
#ifdef MVMZ_PS4
    JS_SetPropertyStr(ctx, host, "platform", JS_NewString(ctx, "ps4"));
#else
    JS_SetPropertyStr(ctx, host, "platform", JS_NewString(ctx, "pc"));
#endif
    if (g_renderer && g_renderer->init(ctx, host) != 0) {
        mvmz_log("headless: renderer init failed");
        return 1;
    }
    JS_SetPropertyStr(ctx, global, "__host", host);
    sampler_install(rt, ctx);
    mvmz_log("headless: %s", g_renderer ? "rendering with the WebGL binding" : "null WebGL");

    static const char *const null_files[] = {"webgl1-consts.js", "browser.js", "nullgl.js", "scenario.js", NULL};
    static const char *const render_files[] = {"webgl1-consts.js", "browser.js", "webgl-native.js", "scenario.js", NULL};
    // bench mode: MVMZ_HEADLESS_BENCH=<script> (tools/bench/mz-bench.js) instead of scenario.js
    static const char *const bench_files[] = {"webgl1-consts.js", "browser.js", "nullgl.js", "bench-adapter.js", "", NULL};
    static const char *const render_bench_files[] = {"webgl1-consts.js", "browser.js", "webgl-native.js",
                                                     "bench-adapter.js", "", NULL};
    const char *bench = getenv("MVMZ_HEADLESS_BENCH");
    const char *const *harness_files = bench ? (g_renderer ? render_bench_files : bench_files)
                                             : g_renderer ? render_files : null_files;
    for (int i = 0; harness_files[i]; i++) {
        char path[1100];
        if (!harness_files[i][0])
            snprintf(path, sizeof path, "%s", bench);
        else
            snprintf(path, sizeof path, "%s/%s", harness_dir, harness_files[i]);
        if (mvmz_js_eval_file(ctx, path) != 0) {
            mvmz_log("headless: harness file failed: %s", harness_files[i]);
            return 1;
        }
    }
    if (getenv("MVMZ_PROFILE")) {
        char path[1100];
        snprintf(path, sizeof path, "%s/profile.js", harness_dir);
        if (mvmz_js_eval_file(ctx, path) != 0)
            return 1;
    }
    JSValue loop = JS_GetPropertyStr(ctx, global, "__loop");

    snprintf(g_phase.name, sizeof g_phase.name, "boot");
    snprintf(g_gpu.name, sizeof g_gpu.name, "boot");
    snprintf(g_frame.name, sizeof g_frame.name, "boot");
    double t_start = mvmz_mono_ms();
    if (call_loop(ctx, loop, "start", 0) < 0)
        g_exit_requested = 1;
    mvmz_js_run_jobs(rt);
    mvmz_log("headless: index.html scripts done in %.1f ms (compile+run of all game scripts so far %.1f ms)",
             mvmz_mono_ms() - t_start, g_total_script_ms);

    int frame = 0;
    double prev_start = -1;
    for (; frame < max_frames && g_exit_requested < 0; frame++) {
        double t0 = mvmz_mono_ms();
        if (g_renderer && prev_start >= 0 && g_frame.n < g_gpu.n)
            phase_add(&g_frame, t0 - prev_start);   // the previous frame, start to start
        prev_start = t0;
        g_check_ms = 0;
        g_vnow += FRAME_MS;
        sampler_begin();
        // tasks (timers, loads) then microtasks, repeatedly; then animation frame callbacks
        while (call_loop(ctx, loop, "runTask", g_vnow) > 0)
            mvmz_js_run_jobs(rt);
        mvmz_js_run_jobs(rt);
        call_loop(ctx, loop, "runFrame", g_vnow);
        mvmz_js_run_jobs(rt);
        double t1 = mvmz_mono_ms();
        sampler_end();
        phase_add(&g_phase, t1 - t0 - g_check_ms);
        if (t1 - t0 - g_check_ms >= 50.0)
            mvmz_log("headless: slow frame %d: %.1f ms", frame, t1 - t0 - g_check_ms);
        double present_ms = g_renderer ? g_renderer->present() : 0;
        if (g_renderer)
            phase_add(&g_gpu, present_ms);
        fullframe_host(t1 - t0 - g_check_ms, present_ms);
        // the scenario's own work (dispatching input, bookkeeping) is outside the measured time
        call_loop(ctx, loop, "afterFrame", frame);
        mvmz_js_run_jobs(rt);
    }
    sampler_report(g_phase.name, g_phase.n);
    phase_flush();
    fullframe_flush();
    sampler_uninstall(rt);
    if (frame >= max_frames)
        mvmz_log("headless: frame limit %d reached", max_frames);

    JSMemoryUsage mu;
    JS_ComputeMemoryUsage(rt, &mu);
    mvmz_log("headless: %d frames, wall %.1f s, all game scripts compile+run %.1f ms, JS heap %.1f MB"
             " (%lld objects, %lld strings)",
             frame, (mvmz_mono_ms() - t_start) / 1000.0, g_total_script_ms, mu.malloc_size / 1048576.0,
             (long long)mu.obj_count, (long long)mu.str_count);

    JS_FreeValue(ctx, loop);
    JS_FreeValue(ctx, global);
    int code = g_exit_requested < 0 ? 2 : g_exit_requested;
    double tf = mvmz_mono_ms();
    JS_FreeContext(ctx);
    JS_FreeRuntime(rt);
    JS_SetDateNowFunc(NULL);
    mvmz_log("headless: runtime freed in %.0f ms", mvmz_mono_ms() - tf);
    return code;
}

#ifndef MVMZ_SPIKE_LIB
int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "usage: %s <game dir> <harness dir> [max frames]\n", argv[0]);
        return 2;
    }
    return headless_run(argv[1], argv[2], argc > 3 ? atoi(argv[3]) : 0);
}
#endif
