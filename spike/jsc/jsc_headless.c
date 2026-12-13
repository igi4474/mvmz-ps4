// JSC trial, milestone 1 (docs/JSC-STUDY.md §11): the headless runner of spike/headless.c on
// JavaScriptCore through its C API. Same harness files, same host functions, same frame loop, so
// both engines run identical JS (tools/bench/mz-bench.js through MVMZ_HEADLESS_BENCH); only the
// engine differs. Game scripts go through strres as in the QuickJS host (it runs its sandbox on
// QuickJS, linked for that alone).
//
//   jsc_headless <game dir (with index.html)> <harness dir (spike/headless)> [max frames]
//
// Microtasks: JSC drains them when the outermost API call returns (JSLock release), the point
// where the QuickJS host calls JS_ExecutePendingJob.
#include <JavaScriptCore/JavaScript.h>
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "host/clock.h"
#include "host/fileio.h"
#include "host/log.h"
#include "js/strres.h"
#include "spike/fullframe.h"

// Render mode (milestone 2): the WebGL binding compiled for JSC (src/webgl/webgl.c on the engine
// layer's JSC side) and spike/render.c's decoding and present; same layout as HeadlessRenderer.
typedef struct {
    int (*init)(JSContextRef ctx, JSValueRef host);
    double (*present)(void);
    void (*shot)(const char *path);
    const char *shot_dir;
} JscRenderer;
static const JscRenderer *g_renderer;
static int g_shot_seq;
void mvmz_webgl_jsc_release_dead(void);   // src/webgl/webgl.c, JSC copy
void jsc_headless_set_renderer(const JscRenderer *r)
{
    g_renderer = r;
}

#define FRAME_MS (1000.0 / 60.0)

static char g_game_dir[1024], g_harness_dir[1024];
static double g_vnow, g_total_script_ms;
static int g_exit_requested = -1;

// Set by the trial app once JSC's dataLog goes into memory (jsc_datalog.cpp): a marker line starts
// every frame there, so compile and GC reports can be matched to frames.
int jsc_headless_frame_marks;
void jsc_datalog_mark(const char *line);
#define SLOW_FRAME_MS 50.0

// JavaScriptCore SPI (JSBasePrivate.h, not among the installed headers)
JSObjectRef JSGetMemoryUsageStatistics(JSContextRef ctx);

static double stat_num(JSContextRef ctx, JSObjectRef o, const char *name)
{
    JSStringRef k = JSStringCreateWithUTF8CString(name);
    JSValueRef v = JSObjectGetProperty(ctx, o, k, NULL);
    JSStringRelease(k);
    return v ? JSValueToNumber(ctx, v, NULL) : -1;
}

static void log_heap(JSContextRef ctx)
{
    JSObjectRef st = JSGetMemoryUsageStatistics(ctx);
    if (!st)
        return;
    mvmz_log("jsc_headless: JS heap %.1f MB (capacity %.1f MB, extra %.1f MB), %.0f objects",
             stat_num(ctx, st, "heapSize") / 1048576.0, stat_num(ctx, st, "heapCapacity") / 1048576.0,
             stat_num(ctx, st, "extraMemorySize") / 1048576.0, stat_num(ctx, st, "objectCount"));
}

// ------------------------------------------------------------------ per-phase frame statistics
typedef struct {
    char name[64];
    double *ms;
    int n, cap;
} Phase;
static Phase g_phase;

static int cmp_double(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y;
}

static void phase_flush(void)
{
    Phase *p = &g_phase;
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
        mvmz_log("PHASE %-14s frames %5d  mean %6.2f  p50 %6.2f  p90 %6.2f  p99 %7.2f  max %7.2f ms"
                 "  >16.7ms %d  >33.3ms %d",
                 p->name, p->n, sum / p->n, PCT(0.5), PCT(0.9), PCT(0.99), p->ms[p->n - 1], over16, over33);
#undef PCT
    }
    p->n = 0;
}

static void phase_add(double ms)
{
    Phase *p = &g_phase;
    if (p->n == p->cap) {
        p->cap = p->cap ? p->cap * 2 : 1024;
        p->ms = realloc(p->ms, sizeof(double) * (size_t)p->cap);
    }
    p->ms[p->n++] = ms;
}

// ------------------------------------------------------------------ helpers
static char *to_utf8(JSContextRef ctx, JSValueRef v)   // caller frees; NULL on failure
{
    JSStringRef s = JSValueToStringCopy(ctx, v, NULL);
    if (!s)
        return NULL;
    size_t cap = JSStringGetMaximumUTF8CStringSize(s);
    char *out = malloc(cap);
    if (out)
        JSStringGetUTF8CString(s, out, cap);
    JSStringRelease(s);
    return out;
}

static void log_exception(JSContextRef ctx, JSValueRef exc)
{
    char *msg = to_utf8(ctx, exc);
    char *stack = NULL;
    if (JSValueIsObject(ctx, exc)) {
        JSStringRef k = JSStringCreateWithUTF8CString("stack");
        JSValueRef st = JSObjectGetProperty(ctx, (JSObjectRef)exc, k, NULL);
        JSStringRelease(k);
        if (st && !JSValueIsUndefined(ctx, st))
            stack = to_utf8(ctx, st);
    }
    mvmz_log("[exception] %s%s%s", msg ? msg : "?", stack ? "\n" : "", stack ? stack : "");
    free(msg);
    free(stack);
}

static void set_fn(JSContextRef ctx, JSObjectRef obj, const char *name, JSObjectCallAsFunctionCallback cb)
{
    JSStringRef s = JSStringCreateWithUTF8CString(name);
    JSObjectSetProperty(ctx, obj, s, JSObjectMakeFunctionWithCallback(ctx, s, cb), kJSPropertyAttributeNone, NULL);
    JSStringRelease(s);
}

static void set_value(JSContextRef ctx, JSObjectRef obj, const char *name, JSValueRef v)
{
    JSStringRef s = JSStringCreateWithUTF8CString(name);
    JSObjectSetProperty(ctx, obj, s, v, kJSPropertyAttributeNone, NULL);
    JSStringRelease(s);
}

// Game files are looked up case-insensitively (copied from spike/headless.c).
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

// ------------------------------------------------------------------ host functions
#define HOST_FN(name)                                                                                              \
    static JSValueRef name(JSContextRef ctx, JSObjectRef fn, JSObjectRef self, size_t argc, const JSValueRef argv[], \
                           JSValueRef *exc)

HOST_FN(h_now)
{
    return JSValueMakeNumber(ctx, g_vnow);
}

HOST_FN(h_real_now)
{
    return JSValueMakeNumber(ctx, mvmz_mono_ms());
}

HOST_FN(h_log)
{
    char *s = argc ? to_utf8(ctx, argv[0]) : NULL;
    if (s)
        mvmz_log("%s", s);
    free(s);
    return JSValueMakeUndefined(ctx);
}

static void free_bytes(void *bytes, void *ctx)
{
    (void)ctx;
    free(bytes);
}

// read(relPath, mode): "text" -> string, "bin" -> ArrayBuffer, number n -> the first n bytes
HOST_FN(h_read)
{
    char *rel = argc ? to_utf8(ctx, argv[0]) : NULL;
    if (!rel)
        return JSValueMakeNull(ctx);
    char path[1024];
    int ok = resolve_ci(g_game_dir, rel, path, sizeof path);
    free(rel);
    if (!ok)
        return JSValueMakeNull(ctx);
    int head = 0, text = 0;
    if (argc > 1 && JSValueIsNumber(ctx, argv[1]))
        head = (int)JSValueToNumber(ctx, argv[1], NULL);
    else if (argc > 1) {
        char *m = to_utf8(ctx, argv[1]);
        text = m && !strcmp(m, "text");
        free(m);
    }
    size_t len;
    uint8_t *data = mvmz_read_file(path, &len);
    if (!data)
        return JSValueMakeNull(ctx);
    if (head > 0 && (size_t)head < len)
        len = (size_t)head;
    if (text) {
        char *z = malloc(len + 1);
        memcpy(z, data, len);
        z[len] = 0;
        free(data);
        JSStringRef s = JSStringCreateWithUTF8CString(z);
        free(z);
        JSValueRef v = JSValueMakeString(ctx, s);
        JSStringRelease(s);
        return v;
    }
    if (len == 0) {
        free(data);
        data = malloc(1);
    }
    return JSObjectMakeArrayBufferWithBytesNoCopy(ctx, data, len, free_bytes, NULL, exc);
}

// evalFile(relPath, fromHarness): runs a script in the global scope; logs its time
HOST_FN(h_eval_file)
{
    char *rel = argc ? to_utf8(ctx, argv[0]) : NULL;
    if (!rel)
        return JSValueMakeBoolean(ctx, false);
    int harness = argc > 1 && JSValueToBoolean(ctx, argv[1]);
    char path[1024];
    int ok = harness ? (snprintf(path, sizeof path, "%s/%s", g_harness_dir, rel), mvmz_file_exists(path) == 1)
                     : resolve_ci(g_game_dir, rel, path, sizeof path);
    size_t len;
    uint8_t *src = ok ? mvmz_read_file(path, &len) : NULL;
    if (!src) {
        mvmz_log("script not found: %s", rel);
        free(rel);
        return JSValueMakeBoolean(ctx, false);
    }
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
        }
    }
    char *z = malloc(len + 1);
    memcpy(z, src, len);
    z[len] = 0;
    free(src);
    JSStringRef script = JSStringCreateWithUTF8CString(z), url = JSStringCreateWithUTF8CString(rel);
    free(z);
    double t0 = mvmz_mono_ms();
    JSValueRef e = NULL;
    JSEvaluateScript(ctx, script, NULL, url, 1, &e);
    double t1 = mvmz_mono_ms();
    JSStringRelease(script);
    JSStringRelease(url);
    if (e)
        log_exception(ctx, e);
    if (!harness) {
        g_total_script_ms += t1 - t0;
        mvmz_log("SCRIPT %-48s %8zu bytes  compile+run %7.2f ms%s", rel, len, t1 - t0, e ? "  (error)" : "");
    }
    free(rel);
    return JSValueMakeBoolean(ctx, e == NULL);
}

static void take_shot(const char *tag)
{
    if (!g_renderer || !g_renderer->shot_dir)
        return;
    const char *base = strrchr(g_game_dir, '/');
    base = base ? base + 1 : g_game_dir;
    char path[1400];
    snprintf(path, sizeof path, "%s/%s-jsc-%02d-%s.png", g_renderer->shot_dir, base, ++g_shot_seq, tag);
    g_renderer->shot(path);
}

HOST_FN(h_shot)
{
    char *s = argc ? to_utf8(ctx, argv[0]) : NULL;
    take_shot(s ? s : "shot");
    free(s);
    return JSValueMakeUndefined(ctx);
}

// benchFrame(phase, update ms, render ms, measured): mz-bench's phase frames (spike/fullframe.c)
HOST_FN(h_bench_frame)
{
    char *phase = argc ? to_utf8(ctx, argv[0]) : NULL;
    if (fullframe_bench(phase ? phase : "?", argc > 1 ? JSValueToNumber(ctx, argv[1], NULL) : 0,
                        argc > 2 ? JSValueToNumber(ctx, argv[2], NULL) : 0,
                        argc > 3 ? JSValueToBoolean(ctx, argv[3]) : 1))
        take_shot(phase ? phase : "bench");   // the first measured frame (same frame on every engine)
    free(phase);
    return JSValueMakeUndefined(ctx);
}

HOST_FN(h_phase)
{
    take_shot(g_phase.name);   // the last frame of the phase that ends here
    phase_flush();
    char *s = argc ? to_utf8(ctx, argv[0]) : NULL;
    snprintf(g_phase.name, sizeof g_phase.name, "%s", s ? s : "?");
    free(s);
    return JSValueMakeUndefined(ctx);
}

HOST_FN(h_exit)
{
    g_exit_requested = argc ? (int)JSValueToNumber(ctx, argv[0], NULL) : 0;
    return JSValueMakeUndefined(ctx);
}

// loop[method](arg) -> number (0 if not a number); -1 on an exception
static int call_loop(JSContextRef ctx, JSObjectRef loop, const char *method, double arg)
{
    JSStringRef k = JSStringCreateWithUTF8CString(method);
    JSValueRef f = JSObjectGetProperty(ctx, loop, k, NULL);
    JSStringRelease(k);
    if (!f || !JSValueIsObject(ctx, f))
        return 0;
    JSValueRef a = JSValueMakeNumber(ctx, arg), e = NULL;
    JSValueRef r = JSObjectCallAsFunction(ctx, (JSObjectRef)f, loop, 1, &a, &e);
    if (e) {
        log_exception(ctx, e);
        return -1;
    }
    return r && JSValueIsNumber(ctx, r) ? (int)JSValueToNumber(ctx, r, NULL) : 0;
}

int jsc_headless_run(const char *game_dir, const char *harness_dir, int max_frames)
{
    snprintf(g_game_dir, sizeof g_game_dir, "%s", game_dir);
    snprintf(g_harness_dir, sizeof g_harness_dir, "%s", harness_dir);
    if (max_frames <= 0)
        max_frames = 20000;
    g_vnow = 0;   // every run starts fresh (the trial runs each engine twice in one process)
    g_total_script_ms = 0;
    g_exit_requested = -1;
    g_phase.n = 0;
    g_shot_seq = 0;
    fullframe_reset();
    mvmz_log("jsc_headless: creating the context (JSC initialises here)");
    double tc = mvmz_mono_ms();
    JSGlobalContextRef ctx = JSGlobalContextCreate(NULL);
    mvmz_log("jsc_headless: context ready in %.1f ms", mvmz_mono_ms() - tc);
    JSObjectRef global = JSContextGetGlobalObject(ctx);
    JSObjectRef host = JSObjectMake(ctx, NULL, NULL);
    set_fn(ctx, host, "now", h_now);
    set_fn(ctx, host, "realNow", h_real_now);
    set_fn(ctx, host, "log", h_log);
    set_fn(ctx, host, "read", h_read);
    set_fn(ctx, host, "evalFile", h_eval_file);
    set_fn(ctx, host, "phase", h_phase);
    set_fn(ctx, host, "exit", h_exit);
    set_fn(ctx, host, "shot", h_shot);
    set_fn(ctx, host, "benchFrame", h_bench_frame);
    if (getenv("MVMZ_BENCH_CFG")) {
        JSStringRef cfg = JSStringCreateWithUTF8CString(getenv("MVMZ_BENCH_CFG"));
        set_value(ctx, host, "benchCfg", JSValueMakeString(ctx, cfg));
        JSStringRelease(cfg);
    }
    JSStringRef plat = JSStringCreateWithUTF8CString(
#ifdef MVMZ_PS4
        "ps4"
#else
        "pc"
#endif
    );
    set_value(ctx, host, "platform", JSValueMakeString(ctx, plat));
    JSStringRelease(plat);
    if (g_renderer && g_renderer->init(ctx, host) != 0) {
        mvmz_log("jsc_headless: renderer init failed");
        JSGlobalContextRelease(ctx);
        return 1;
    }
    set_value(ctx, global, "__host", host);
    mvmz_log("jsc_headless: JavaScriptCore, game %s, %s", game_dir,
             g_renderer ? "rendering with the WebGL binding" : "null WebGL");

    static const char *const null_files[] = {"webgl1-consts.js", "browser.js", "nullgl.js", "scenario.js", NULL};
    static const char *const render_files[] = {"webgl1-consts.js", "browser.js", "webgl-native.js", "scenario.js", NULL};
    static const char *const bench_files[] = {"webgl1-consts.js", "browser.js", "nullgl.js", "bench-adapter.js", "", NULL};
    static const char *const render_bench_files[] = {"webgl1-consts.js", "browser.js", "webgl-native.js",
                                                     "bench-adapter.js", "", NULL};
    const char *bench = getenv("MVMZ_HEADLESS_BENCH");
    const char *const *files = bench ? (g_renderer ? render_bench_files : bench_files)
                                     : g_renderer ? render_files : null_files;
    for (int i = 0; files[i]; i++) {
        char path[1100];
        if (!files[i][0])
            snprintf(path, sizeof path, "%s", bench);
        else
            snprintf(path, sizeof path, "%s/%s", harness_dir, files[i]);
        size_t len;
        char *src = (char *)mvmz_read_file(path, &len);
        if (!src) {
            mvmz_log("jsc_headless: harness file missing: %s", path);
            return 1;
        }
        char *z = malloc(len + 1);
        memcpy(z, src, len);
        z[len] = 0;
        free(src);
        JSStringRef s = JSStringCreateWithUTF8CString(z), u = JSStringCreateWithUTF8CString(path);
        free(z);
        JSValueRef e = NULL;
        JSEvaluateScript(ctx, s, NULL, u, 1, &e);
        JSStringRelease(s);
        JSStringRelease(u);
        if (e) {
            log_exception(ctx, e);
            return 1;
        }
    }
    JSStringRef lk = JSStringCreateWithUTF8CString("__loop");
    JSValueRef lv = JSObjectGetProperty(ctx, global, lk, NULL);
    JSStringRelease(lk);
    if (!lv || !JSValueIsObject(ctx, lv)) {
        mvmz_log("jsc_headless: no __loop");
        return 1;
    }
    JSObjectRef loop = (JSObjectRef)lv;
    JSValueProtect(ctx, loop);

    snprintf(g_phase.name, sizeof g_phase.name, "boot");
    double t_start = mvmz_mono_ms();
    if (call_loop(ctx, loop, "start", 0) < 0)
        g_exit_requested = 1;
    int frame = 0;
    for (; frame < max_frames && g_exit_requested < 0; frame++) {
        double t0 = mvmz_mono_ms();
        char mark[64];
        if (jsc_headless_frame_marks) {   // JSC's own reports (compiles, GC) fall between these
            snprintf(mark, sizeof mark, "== frame %d\n", frame);
            jsc_datalog_mark(mark);
        }
        g_vnow += FRAME_MS;
        while (call_loop(ctx, loop, "runTask", g_vnow) > 0) {
        }
        call_loop(ctx, loop, "runFrame", g_vnow);
        double ms = mvmz_mono_ms() - t0;
        phase_add(ms);
        fullframe_host(ms, g_renderer ? g_renderer->present() : 0);
        if (ms >= SLOW_FRAME_MS) {
            mvmz_log("jsc_headless: slow frame %d: %.1f ms", frame, ms);
            if (jsc_headless_frame_marks) {
                snprintf(mark, sizeof mark, "== slow frame %d: %.1f ms\n", frame, ms);
                jsc_datalog_mark(mark);
            }
        }
        call_loop(ctx, loop, "afterFrame", frame);
    }
    log_heap(ctx);
    phase_flush();
    fullframe_flush();
    if (frame >= max_frames)
        mvmz_log("jsc_headless: frame limit %d reached", max_frames);
    mvmz_log("jsc_headless: %d frames, wall %.1f s, all game scripts %.1f ms", frame,
             (mvmz_mono_ms() - t_start) / 1000.0, g_total_script_ms);
    JSValueUnprotect(ctx, loop);
    JSGlobalContextRelease(ctx);
    if (g_renderer)   // the GL objects of the objects JSC finalized as it went: delete them now
        mvmz_webgl_jsc_release_dead();
    return g_exit_requested < 0 ? 2 : g_exit_requested;
}

#ifndef MVMZ_JSC_LIB
int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "usage: %s <game dir> <harness dir> [max frames]\n", argv[0]);
        return 2;
    }
    return jsc_headless_run(argv[1], argv[2], argc > 3 ? atoi(argv[3]) : 0);
}
#endif
