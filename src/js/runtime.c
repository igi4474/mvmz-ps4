#include "js/runtime.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "host/clock.h"
#include "host/fileio.h"
#include "host/jshost.h"
#include "host/log.h"
#include "host/workers.h"
#include "js/loop.h"
#include "js/prelude.h"
#include "js/sampler.h"
#include "js/stats.h"
#include "js/strres.h"
#include "audio/audio_js.h"
#include "canvas/c2d.h"
#include "media/image.h"
#include "net/files.h"
#include "net/text.h"
#include "nwjs/fs.h"
#include "nwjs/hash.h"
#include "nwjs/lzstring.h"
#include "nwjs/zlib.h"
#include "webgl/webgl.h"

#define FRAME_MS (1000.0 / 60.0)

static const MvmzRuntimeConfig *g_cfg;
static double g_origin;          // mono ms at start (performance.now() origin)
static double g_vnow;            // virtual clock
static int64_t g_date_anchor;    // Date.now() at start
static int g_exit_code;          // -1 running
static char g_index_dir[1024];
static char g_user_dir[PATH_MAX];
static char g_shot_pending[128];
static JSValue g_after_frame = JS_UNDEFINED;
static JSValue g_set_pad = JS_UNDEFINED;   // the prelude's I.setGamepad
static MvmzPad g_pads_sent[4];
static double g_script_ms;

static double rt_now(void)
{
    return g_cfg->virtual_clock ? g_vnow : mvmz_mono_ms() - g_origin;
}

static int64_t rt_date_now(void)
{
    if (g_cfg->virtual_clock)
        return g_date_anchor + (int64_t)g_vnow;
    return mvmz_date_now_ms();
}

void mvmz_runtime_pause_clock(double ms)
{
    g_origin += ms;   // performance.now() and the frame clock skip the pause
}

int mvmz_runtime_find_index(const char *game_dir, char *out, unsigned outsz)
{
    char p[1100];
    snprintf(p, sizeof p, "%s/index.html", game_dir);
    if (mvmz_file_exists(p) == 1) {
        snprintf(out, outsz, "%s", game_dir);
        return 0;
    }
    snprintf(p, sizeof p, "%s/www/index.html", game_dir);
    if (mvmz_file_exists(p) == 1) {
        snprintf(out, outsz, "%s/www", game_dir);
        return 0;
    }
    return -1;
}

// ------------------------------------------------------------------ host functions
static JSValue h_log(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    const char *s = argc ? JS_ToCString(ctx, argv[argc - 1]) : NULL;
    if (s) {
        mvmz_log("%s", s);
        JS_FreeCString(ctx, s);
    }
    return JS_UNDEFINED;
}

static JSValue h_now(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    return JS_NewFloat64(ctx, rt_now());
}

// readFile(relPath, text) -> string | ArrayBuffer | null; relPath relative to the game folder
static JSValue h_read_file(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    const char *rel = argc > 0 ? JS_ToCString(ctx, argv[0]) : NULL;
    if (!rel)
        return JS_EXCEPTION;
    char path[1024];
    int k = mvmz_files_resolve(rel, path, sizeof path);
    JS_FreeCString(ctx, rel);
    if (k != 1)
        return JS_NULL;
    size_t len;
    uint8_t *data = mvmz_read_file(path, &len);
    if (!data)
        return JS_NULL;
    int text = argc > 1 && JS_ToBool(ctx, argv[1]);
    JSValue v = text ? JS_NewStringLen(ctx, (const char *)data, len) : JS_NewArrayBufferCopy(ctx, data, len);
    free(data);
    return v;
}

// realPath(relPath) -> absolute path with the real case, or null
static JSValue h_real_path(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    const char *rel = argc > 0 ? JS_ToCString(ctx, argv[0]) : NULL;
    if (!rel)
        return JS_EXCEPTION;
    char path[1024];
    int k = mvmz_files_resolve(rel, path, sizeof path);
    JS_FreeCString(ctx, rel);
    return k ? JS_NewString(ctx, path) : JS_NULL;
}

static int run_source(JSContext *ctx, const char *src, size_t len, const char *name, int game)
{
    char *resolved = NULL;
    if (game && g_cfg->strres) {
        MvmzStrresInfo si;
        size_t rlen = 0;
        resolved = mvmz_strres_resolve(src, len, &rlen, &si);
        if (resolved) {
            mvmz_log("strres: %s: %d calls resolved (decoder %s, %d names) in %.1f ms", name, si.resolved, si.decoder,
                     si.aliases, si.ms);
            src = resolved;
            len = rlen;
        } else if (si.found) {
            mvmz_log("strres: %s: kept as is: %s (%.1f ms)", name, si.why, si.ms);
        }
    }
    double t0 = mvmz_mono_ms();
    JSValue fn = JS_Eval(ctx, src, len, name, JS_EVAL_TYPE_GLOBAL | JS_EVAL_FLAG_COMPILE_ONLY);
    double t1 = mvmz_mono_ms();
    free(resolved);
    int r = 0;
    if (JS_IsException(fn)) {
        mvmz_loop_report_exception(ctx);
        r = -1;
    } else {
        JSValue v = JS_EvalFunction(ctx, fn);
        if (JS_IsException(v)) {
            mvmz_loop_report_exception(ctx);
            r = -1;
        }
        JS_FreeValue(ctx, v);
    }
    double t2 = mvmz_mono_ms();
    if (game) {
        g_script_ms += t2 - t0;
        if (g_cfg->log_scripts)
            mvmz_log("SCRIPT %-48s %8zu bytes  compile %7.2f ms  run %7.2f ms%s", name, len, t1 - t0, t2 - t1,
                     r ? "  (error)" : "");
    }
    return r;
}

// evalScript(relPath) -> 0 ran, 1 missing, 2 threw (the error is reported). A script that
// throws still counts as loaded for its element's load event, as in a browser.
static JSValue h_eval_script(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    const char *rel = argc > 0 ? JS_ToCString(ctx, argv[0]) : NULL;
    if (!rel)
        return JS_EXCEPTION;
    char path[1024];
    int k = mvmz_files_resolve(rel, path, sizeof path);
    size_t len = 0;
    uint8_t *src = k == 1 ? mvmz_read_file(path, &len) : NULL;
    if (!src) {
        mvmz_log("script not found: %s", rel);
        JS_FreeCString(ctx, rel);
        return JS_NewInt32(ctx, 1);
    }
    int r = run_source(ctx, (const char *)src, len, rel, 1);
    free(src);
    JS_FreeCString(ctx, rel);
    return JS_NewInt32(ctx, r == 0 ? 0 : 2);
}

// evalSource(source, name) -> true | false (inline <script> elements)
static JSValue h_eval_source(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    size_t len;
    const char *src = argc > 0 ? JS_ToCStringLen(ctx, &len, argv[0]) : NULL;
    if (!src)
        return JS_EXCEPTION;
    const char *name = argc > 1 ? JS_ToCString(ctx, argv[1]) : NULL;
    int r = run_source(ctx, src, len, name ? name : "inline", 1);
    JS_FreeCString(ctx, src);
    if (name)
        JS_FreeCString(ctx, name);
    return JS_NewBool(ctx, r == 0);
}

static JSValue h_storage_load(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    if (!g_cfg->storage_file)
        return JS_NULL;
    size_t len;
    uint8_t *data = mvmz_read_file(g_cfg->storage_file, &len);
    if (!data)
        return JS_NULL;
    JSValue v = JS_NewStringLen(ctx, (const char *)data, len);
    free(data);
    return v;
}

// storageSave(json): temp file + fsync + rename, so a crash never leaves half a file
static JSValue h_storage_save(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    if (!g_cfg->storage_file)
        return JS_FALSE;
    size_t len;
    const char *s = argc ? JS_ToCStringLen(ctx, &len, argv[0]) : NULL;
    if (!s)
        return JS_EXCEPTION;
    char tmp[1100];
    snprintf(tmp, sizeof tmp, "%s.tmp", g_cfg->storage_file);
    FILE *f = fopen(tmp, "wb");
    int ok = f && fwrite(s, 1, len, f) == len && fflush(f) == 0 && fsync(fileno(f)) == 0;
    if (f && fclose(f) != 0)
        ok = 0;
    if (ok && rename(tmp, g_cfg->storage_file) != 0)
        ok = 0;
    if (!ok) {
        mvmz_log("storage: cannot write %s: %s", g_cfg->storage_file, strerror(errno));
        unlink(tmp);
    }
    JS_FreeCString(ctx, s);
    return JS_NewBool(ctx, ok);
}

static JSValue h_exit(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    int code = 0;
    if (argc)
        JS_ToInt32(ctx, &code, argv[0]);
    if (g_exit_code < 0)
        g_exit_code = code;
    return JS_UNDEFINED;
}

// shot(name): PNG of this frame, written after it is drawn (test API; needs a shot folder)
// gc(): a full collection now (tests: finalizers of dropped native objects)
static JSValue h_gc(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    JS_RunGC(JS_GetRuntime(ctx));
    return JS_UNDEFINED;
}

// STATS: what MV/MZ shows (scene, map id, player tile, events, the map's display name), so slow
// stretches in a console log can be found again on the PC
static void stats_where(JSContext *ctx)
{
    static const char src[] =
        "(()=>{try{const S=globalThis.SceneManager,s=S&&S._scene;if(!s)return'';let r=s.constructor.name;"
        "const m=globalThis.$gameMap,p=globalThis.$gamePlayer;"
        "if(m&&m._mapId&&r==='Scene_Map')r+=' map '+m._mapId+(p?' ('+p.x+','+p.y+')':'')+' '+m.events().length+' events'"
        "+(m.displayName&&m.displayName()?' \\''+String(m.displayName()).slice(0,40)+'\\'':'');"
        "return r}catch(e){return''}})()";
    JSValue v = JS_Eval(ctx, src, sizeof src - 1, "<stats>", JS_EVAL_TYPE_GLOBAL);
    const char *w = JS_IsString(v) ? JS_ToCString(ctx, v) : NULL;
    mvmz_stats_set_where(w);
    if (w)
        JS_FreeCString(ctx, w);
    JS_FreeValue(ctx, v);
}

// ---- JS collections: STATS see every automatic one; policy "scene" (mvmz_runtime_set_gc_policy)
// lets the heap grow further between automatic collections and collects at a scene change after
// a fade-out (the screen is black while the new scene loads) instead of in the middle of play.
static int g_gc_policy;          // MVMZ_GC_*
static int g_gc_at_frame_end;    // a scene changed behind a fade-out this frame
static double g_gc_t0;

void mvmz_runtime_set_gc_policy(int policy)
{
    g_gc_policy = policy;
}

#ifdef MVMZ_QJS_BELLARD
static void gc_threshold(JSRuntime *rt)
{
    if (g_gc_policy != MVMZ_GC_SCENE)
        return;
    size_t now = JS_GetMallocSize(rt), grow = now > ((size_t)64 << 20) ? now : (size_t)64 << 20;
    JS_SetGCThreshold(rt, now + grow);   // at least double, or 64 MB more
}

static void gc_observer(JSRuntime *rt, int end)
{
    if (!end) {
        g_gc_t0 = mvmz_mono_ms();
        return;
    }
    mvmz_stats_gc(mvmz_mono_ms() - g_gc_t0, JS_GetMallocSize(rt) / 1048576.0);
    gc_threshold(rt);
}
#endif

// ---- texture memory: a WebGL texture goes when its JS object is collected, so with few collections
// dead textures pile up in GL memory (mv-coffin, 2026-12-12: GL_OUT_OF_MEMORY, map tiles missing).
// Policy "scene" collects at the end of a frame once live textures pass a budget, and every policy
// collects at once when an upload runs out of GL memory (the binding then retries it).
static JSRuntime *g_gc_rt;
static uint64_t g_tex_next = (uint64_t)192 << 20;   // MVMZ_TEX_BUDGET_MB
static uint64_t g_tex_budget = (uint64_t)192 << 20;

static void gc_tex_oom(void)
{
    if (!g_gc_rt)
        return;
    double t0 = mvmz_mono_ms();
    JS_RunGC(g_gc_rt);
    mvmz_log("gc: GL out of memory, collected in %.1f ms", mvmz_mono_ms() - t0);
}

static void gc_tex_budget(JSRuntime *rt)
{
    if (g_gc_policy != MVMZ_GC_SCENE || mvmz_webgl_stats.tex_live < g_tex_next)
        return;
    double t0 = mvmz_mono_ms(), before = mvmz_webgl_stats.tex_live / 1048576.0;
    JS_RunGC(rt);
#ifdef MVMZ_QJS_BELLARD
    gc_threshold(rt);
#endif
    uint64_t after = mvmz_webgl_stats.tex_live, more = (uint64_t)64 << 20;
    // the next check waits for 64 MB more than what stayed alive (in use), at least the budget
    g_tex_next = after + more > g_tex_budget ? after + more : g_tex_budget;
    mvmz_log("gc: textures %.0f MB live, over %.0f MB: collected in %.1f ms, %.0f MB live now", before,
             g_tex_budget / 1048576.0, mvmz_mono_ms() - t0, after / 1048576.0);
}

static void gc_scene_change(JSRuntime *rt)
{
    if (!g_gc_at_frame_end)
        return;
    g_gc_at_frame_end = 0;
    if (g_gc_policy != MVMZ_GC_SCENE)
        return;
    double t0 = mvmz_mono_ms();
    JS_RunGC(rt);
#ifdef MVMZ_QJS_BELLARD
    gc_threshold(rt);
    mvmz_log("gc: scene change, %.1f ms, heap %.1f MB", mvmz_mono_ms() - t0, JS_GetMallocSize(rt) / 1048576.0);
#else
    mvmz_log("gc: scene change, %.1f ms", mvmz_mono_ms() - t0);
#endif
}

static JSValue h_scene_faded(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    g_gc_at_frame_end = 1;
    return JS_UNDEFINED;
}

// ---- sampling profiler (MVMZ_SAMPLE=ms, PC): test API sampleReport(name) logs the table of the
// frames since the previous report and starts a new one
static int g_sample_frames;
static double g_sample_slow;   // MVMZ_SAMPLE_SLOW=ms: a table for each frame with at least ms of JS only

static JSValue h_sample_report(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    const char *name = argc ? JS_ToCString(ctx, argv[0]) : NULL;
    sampler_report(name ? name : "report", g_sample_frames);
    if (name)
        JS_FreeCString(ctx, name);
    g_sample_frames = 0;
    return JS_UNDEFINED;
}

// menu "When behind": at most this many game updates per rendered frame (0 = the engine's rule)
static volatile int g_max_updates;
void mvmz_runtime_set_max_updates(int n)
{
    g_max_updates = n > 0 ? n : 0;
}

static JSValue h_max_updates(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    return JS_NewInt32(ctx, g_max_updates);
}

static JSValue h_real_now(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    return JS_NewFloat64(ctx, mvmz_mono_ms());   // real ms, also under --virtual-clock (benchmarks)
}

static JSValue h_gl_time(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    return JS_NewFloat64(ctx, mvmz_webgl_time(NULL));   // ms inside WebGL methods (MVMZ_GL_TIME=1)
}

static JSValue h_shot(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    if (!g_cfg->shot_dir)
        return JS_FALSE;
    const char *s = argc ? JS_ToCString(ctx, argv[0]) : NULL;
    if (!s)
        return JS_EXCEPTION;
    snprintf(g_shot_pending, sizeof g_shot_pending, "%s", s);
    for (char *c = g_shot_pending; *c; c++)
        if (*c == '/' || *c == '\\')
            *c = '_';
    JS_FreeCString(ctx, s);
    return JS_TRUE;
}

static JSValue h_set_after_frame(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    JS_FreeValue(ctx, g_after_frame);
    g_after_frame = argc ? JS_DupValue(ctx, argv[0]) : JS_UNDEFINED;
    return JS_UNDEFINED;
}

static JSValue h_mem(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    JSMemoryUsage mu;
    JS_ComputeMemoryUsage(JS_GetRuntime(ctx), &mu);
    JSValue o = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, o, "heapUsed", JS_NewFloat64(ctx, (double)mu.malloc_size));
    JS_SetPropertyStr(ctx, o, "heapTotal", JS_NewFloat64(ctx, (double)mu.malloc_limit > 0 ? (double)mu.malloc_limit
                                                                                          : (double)mu.malloc_size));
    return o;
}

static void take_shot(void)
{
    if (!g_shot_pending[0])
        return;
    int w, h;
    uint8_t *px = mvmz_webgl_read_frame(&w, &h);
    if (px) {
        char path[1300];
        snprintf(path, sizeof path, "%s/%s.png", g_cfg->shot_dir, g_shot_pending);
        if (mvmz_image_write_png(path, px, w, h) == 0)
            mvmz_log("runtime: screenshot %s (%dx%d)", path, w, h);
        else
            mvmz_log("runtime: cannot write %s", path);
        free(px);
    } else {
        mvmz_log("runtime: screenshot %s skipped: nothing drawn yet", g_shot_pending);
    }
    g_shot_pending[0] = 0;
}

// ------------------------------------------------------------------ run
// Unhandled rejections are reported like Chrome's "Uncaught (in promise)": only if still
// unhandled after the microtasks have run (a .catch later in a chain marks them handled).
#define MAX_REJECTIONS 64
#ifndef MVMZ_QJS_BELLARD
typedef bool mvmz_js_bool;   // quickjs-ng: callbacks take bool (Bellard: JS_BOOL, see quickjs-bellard-api.h.in)
#endif
static JSValue g_rej_promise[MAX_REJECTIONS], g_rej_reason[MAX_REJECTIONS];
static int g_nrej;

static void promise_rejection_tracker(JSContext *ctx, JSValueConst promise, JSValueConst reason,
                                      mvmz_js_bool is_handled, void *opaque)
{
    if (is_handled) {
        for (int i = 0; i < g_nrej; i++)
            if (JS_VALUE_GET_PTR(g_rej_promise[i]) == JS_VALUE_GET_PTR(promise)) {
                JS_FreeValue(ctx, g_rej_promise[i]);
                JS_FreeValue(ctx, g_rej_reason[i]);
                g_rej_promise[i] = g_rej_promise[--g_nrej];
                g_rej_reason[i] = g_rej_reason[g_nrej];
                break;
            }
        return;
    }
    if (g_nrej < MAX_REJECTIONS) {
        g_rej_promise[g_nrej] = JS_DupValue(ctx, promise);
        g_rej_reason[g_nrej++] = JS_DupValue(ctx, reason);
    }
}

static void report_rejections(JSContext *ctx, int log)
{
    for (int i = 0; i < g_nrej; i++) {
        JSValueConst reason = g_rej_reason[i];
        if (log) {
            const char *s = JS_ToCString(ctx, reason);
            JSValue st = JS_IsError(reason) ? JS_GetPropertyStr(ctx, reason, "stack") : JS_UNDEFINED;
            const char *stack = JS_IsString(st) ? JS_ToCString(ctx, st) : NULL;
            int dup = stack && s && strstr(stack, s) != NULL;
            mvmz_log("[uncaught in promise] %s%s%s", dup ? "" : s ? s : "?", stack && !dup ? "\n" : "", stack ? stack : "");
            if (stack)
                JS_FreeCString(ctx, stack);
            JS_FreeValue(ctx, st);
            if (s)
                JS_FreeCString(ctx, s);
        }
        JS_FreeValue(ctx, g_rej_promise[i]);
        JS_FreeValue(ctx, g_rej_reason[i]);
    }
    g_nrej = 0;
}

static void install_host(JSContext *ctx, JSValue host)
{
    JS_SetPropertyStr(ctx, host, "log", JS_NewCFunction(ctx, h_log, "log", 2));
    JS_SetPropertyStr(ctx, host, "now", JS_NewCFunction(ctx, h_now, "now", 0));
    JS_SetPropertyStr(ctx, host, "readFile", JS_NewCFunction(ctx, h_read_file, "readFile", 2));
    JS_SetPropertyStr(ctx, host, "realPath", JS_NewCFunction(ctx, h_real_path, "realPath", 1));
    JS_SetPropertyStr(ctx, host, "evalScript", JS_NewCFunction(ctx, h_eval_script, "evalScript", 1));
    JS_SetPropertyStr(ctx, host, "evalSource", JS_NewCFunction(ctx, h_eval_source, "evalSource", 2));
    JS_SetPropertyStr(ctx, host, "storageLoad", JS_NewCFunction(ctx, h_storage_load, "storageLoad", 0));
    JS_SetPropertyStr(ctx, host, "storageSave", JS_NewCFunction(ctx, h_storage_save, "storageSave", 1));
    JS_SetPropertyStr(ctx, host, "exit", JS_NewCFunction(ctx, h_exit, "exit", 1));
    JS_SetPropertyStr(ctx, host, "shot", JS_NewCFunction(ctx, h_shot, "shot", 1));
    JS_SetPropertyStr(ctx, host, "gc", JS_NewCFunction(ctx, h_gc, "gc", 0));
    JS_SetPropertyStr(ctx, host, "realNow", JS_NewCFunction(ctx, h_real_now, "realNow", 0));
    JS_SetPropertyStr(ctx, host, "sampleReport", JS_NewCFunction(ctx, h_sample_report, "sampleReport", 1));
    JS_SetPropertyStr(ctx, host, "maxUpdates", JS_NewCFunction(ctx, h_max_updates, "maxUpdates", 0));
    JS_SetPropertyStr(ctx, host, "sceneFaded", JS_NewCFunction(ctx, h_scene_faded, "sceneFaded", 0));
    JS_SetPropertyStr(ctx, host, "glTime", JS_NewCFunction(ctx, h_gl_time, "glTime", 0));
    JS_SetPropertyStr(ctx, host, "setAfterFrame", JS_NewCFunction(ctx, h_set_after_frame, "setAfterFrame", 1));
    JS_SetPropertyStr(ctx, host, "memoryUsage", JS_NewCFunction(ctx, h_mem, "memoryUsage", 0));
#ifdef MVMZ_PS4
    JS_SetPropertyStr(ctx, host, "platform", JS_NewString(ctx, "ps4"));
#else
    JS_SetPropertyStr(ctx, host, "platform", JS_NewString(ctx, "pc"));
#endif
    JS_SetPropertyStr(ctx, host, "gameDir", JS_NewString(ctx, g_index_dir));
    JS_SetPropertyStr(ctx, host, "userDir", JS_NewString(ctx, g_user_dir));
    JS_SetPropertyStr(ctx, host, "engine", JS_NewString(ctx, JS_GetVersion()));
    mvmz_loop_init(ctx, host, rt_now);
    mvmz_workers_start(2);   // sound decoding (DESIGN 5.5)
    mvmz_text_install(ctx, host);
    mvmz_image_install(ctx, host);
    mvmz_fs_install(ctx, host);
    mvmz_zlib_install(ctx, host);
    mvmz_hash_install(ctx, host);
    mvmz_lzstring_install(ctx, host);
    mvmz_c2d_install(ctx, host);
    mvmz_audio_install(ctx, host);
}

// Hands the platform's pads to the Gamepad objects; only changes are sent.
static void feed_pads(JSContext *ctx, const MvmzPlatform *pf)
{
    if (!pf->pads || !JS_IsFunction(ctx, g_set_pad))
        return;
    MvmzPad pads[4];
    memset(pads, 0, sizeof pads);
    pf->pads(pads);
    for (int i = 0; i < 4; i++) {
        if (!memcmp(&pads[i], &g_pads_sent[i], sizeof pads[i]))
            continue;
        g_pads_sent[i] = pads[i];
        JSValue args[3] = {JS_NewInt32(ctx, i), JS_NewString(ctx, pads[i].id), JS_NULL};
        if (pads[i].connected) {
            JSValue st = JS_NewObject(ctx), b = JS_NewArray(ctx), a = JS_NewArray(ctx);
            for (int k = 0; k < 17; k++)
                JS_SetPropertyUint32(ctx, b, k, JS_NewFloat64(ctx, pads[i].buttons[k]));
            for (int k = 0; k < 4; k++)
                JS_SetPropertyUint32(ctx, a, k, JS_NewFloat64(ctx, pads[i].axes[k]));
            JS_SetPropertyStr(ctx, st, "buttons", b);
            JS_SetPropertyStr(ctx, st, "axes", a);
            args[2] = st;
        }
        JSValue r = JS_Call(ctx, g_set_pad, JS_UNDEFINED, 3, args);
        if (JS_IsException(r))
            mvmz_loop_report_exception(ctx);
        JS_FreeValue(ctx, r);
        for (int k = 0; k < 3; k++)
            JS_FreeValue(ctx, args[k]);
    }
}

int mvmz_runtime_run(const MvmzRuntimeConfig *cfg, const MvmzPlatform *pf)
{
    g_cfg = cfg;
    g_exit_code = -1;
    g_script_ms = 0;
    g_shot_pending[0] = 0;
    if (mvmz_runtime_find_index(cfg->game_dir, g_index_dir, sizeof g_index_dir) != 0) {
        mvmz_log("runtime: no index.html in %s or %s/www", cfg->game_dir, cfg->game_dir);
        return 1;
    }
    mvmz_files_init(g_index_dir);
    if (strcmp(g_index_dir, cfg->game_dir))   // www/ deployment: package.json sits one folder up
        mvmz_files_add_root(cfg->game_dir);
    // the user folder (see MvmzRuntimeConfig.user_dir)
    char user_want[1024];
    if (cfg->user_dir)
        snprintf(user_want, sizeof user_want, "%s", cfg->user_dir);
    else
        snprintf(user_want, sizeof user_want, "%s/mvmz-user", cfg->game_dir);
    g_user_dir[0] = 0;
    static const char *const user_subdirs[] = {"Users/player/AppData/Roaming", "Users/player/AppData/Local/Temp",
                                               "Users/player/Documents", "Users/Public", "ProgramData"};
    int user_ok = mvmz_mkdir_p(user_want) == 0;
    for (size_t i = 0; user_ok && i < sizeof user_subdirs / sizeof user_subdirs[0]; i++) {
        char sub[1100];
        snprintf(sub, sizeof sub, "%s/%s", user_want, user_subdirs[i]);
        user_ok = mvmz_mkdir_p(sub) == 0;
    }
    if (user_ok && realpath(user_want, g_user_dir)) {
        // a root of its own unless it lies inside the index folder (a whole path component: a
        // sibling such as /games/Foo-user next to /games/Foo is outside)
        size_t n = strlen(g_index_dir);
        int inside = !strncmp(g_user_dir, g_index_dir, n) && (g_user_dir[n] == 0 || g_user_dir[n] == '/');
        if (!inside)
            mvmz_files_add_root(g_user_dir);
    } else {
        mvmz_log("runtime: cannot create the user folder %s: %s", user_want, strerror(errno));
        g_user_dir[0] = 0;
    }

    JSRuntime *rt = mvmz_js_new_runtime();
    g_origin = mvmz_mono_ms();
    g_vnow = 0;
    g_date_anchor = mvmz_date_now_ms();
    JS_SetDateNowFunc(rt_date_now);
    JS_SetHostPromiseRejectionTracker(rt, promise_rejection_tracker, NULL);
    JSContext *ctx = mvmz_js_new_context(rt);
    mvmz_log("runtime: QuickJS %s, game %s%s", JS_GetVersion(), g_index_dir,
             cfg->virtual_clock ? ", virtual clock" : "");
    if (sampler_install(rt, ctx) && getenv("MVMZ_SAMPLE_SLOW"))   // MVMZ_SAMPLE set
        g_sample_slow = atof(getenv("MVMZ_SAMPLE_SLOW"));
    if (mvmz_webgl_init(ctx) != 0) {
        mvmz_log("runtime: WebGL init failed");
        return 1;
    }

    JSValue global = JS_GetGlobalObject(ctx);
    JSValue host = JS_NewObject(ctx);
    install_host(ctx, host);
    JSValue host_keep = JS_DupValue(ctx, host);
    // the prelude takes __mvmz into its closures and deletes the global
    JS_SetPropertyStr(ctx, global, "__mvmz", host);
    double tp = mvmz_mono_ms();
    for (const MvmzPreludeFile *f = mvmz_prelude_files; f->name; f++) {
        if (mvmz_js_eval(ctx, f->src, f->len, f->name) != 0) {
            mvmz_log("runtime: prelude %s failed", f->name);
            JS_FreeValue(ctx, global);
            JS_FreeValue(ctx, host_keep);
            g_exit_code = 1;
            goto out;
        }
    }
    mvmz_log("runtime: prelude ready in %.1f ms", mvmz_mono_ms() - tp);
    g_set_pad = JS_GetPropertyStr(ctx, host_keep, "setGamepad");
    memset(g_pads_sent, 0, sizeof g_pads_sent);
    for (int i = 0; i < 8 && cfg->test_scripts[i]; i++) {
        if (mvmz_js_eval_file(ctx, cfg->test_scripts[i]) != 0) {
            mvmz_log("runtime: test script %s failed", cfg->test_scripts[i]);
            JS_FreeValue(ctx, global);
            JS_FreeValue(ctx, host_keep);
            g_exit_code = 1;
            goto out;
        }
    }
    JSValue boot = JS_GetPropertyStr(ctx, global, "__mvmzBoot");
    JS_FreeValue(ctx, global);
    JS_FreeValue(ctx, host_keep);
    double tb = mvmz_mono_ms();
    JSValue r = JS_Call(ctx, boot, JS_UNDEFINED, 0, NULL);
    JS_FreeValue(ctx, boot);
    if (JS_IsException(r)) {
        mvmz_js_log_exception(ctx);
        g_exit_code = 1;
    }
    JS_FreeValue(ctx, r);
    mvmz_loop_microtasks(ctx);
    mvmz_log("runtime: index.html scripts ran in %.1f ms (game scripts %.1f ms)", mvmz_mono_ms() - tb, g_script_ms);

    int frame = 0;
    double next = mvmz_mono_ms();
    mvmz_stats_init(cfg->stats_interval);
    if (getenv("MVMZ_GC") && !strcmp(getenv("MVMZ_GC"), "scene"))
        g_gc_policy = MVMZ_GC_SCENE;
#ifdef MVMZ_QJS_BELLARD
    JS_SetGCObserver(gc_observer);
    gc_threshold(rt);
#endif
    if (getenv("MVMZ_TEX_BUDGET_MB"))
        g_tex_budget = g_tex_next = (uint64_t)atoi(getenv("MVMZ_TEX_BUDGET_MB")) << 20;
    g_gc_rt = rt;
    mvmz_webgl_set_oom_handler(gc_tex_oom);
    if (g_gc_policy == MVMZ_GC_SCENE)
        mvmz_log("gc: policy scene (collect at scene changes after a fade-out, and when textures pass %.0f MB; heap "
                 "may double between collections)",
                 g_tex_budget / 1048576.0);
    while (g_exit_code < 0) {
        if (cfg->max_frames && frame >= cfg->max_frames) {
            mvmz_log("runtime: frame limit %d reached", cfg->max_frames);
            g_exit_code = 2;
            break;
        }
        if (pf->poll && pf->poll()) {
            g_exit_code = 0;
            break;
        }
        if (cfg->virtual_clock)
            g_vnow += FRAME_MS;
        double frame_start = mvmz_mono_ms();
        double now = rt_now();
        sampler_begin();
        g_sample_frames++;
        feed_pads(ctx, pf);
        mvmz_workers_drain(ctx, cfg->virtual_clock);
        mvmz_audio_js_pump(ctx, now / 1000.0);
        mvmz_loop_run_tasks(ctx, now);
        mvmz_loop_run_frame(ctx, now);
        report_rejections(ctx, 1);
        mvmz_webgl_check_errors("during the frame");
        sampler_end();
        double js_ms = mvmz_mono_ms() - frame_start, present_ms = 0;
        if (g_sample_slow > 0) {
            char name[48];
            snprintf(name, sizeof name, "slow%.0fms", js_ms);
            sampler_report(js_ms >= g_sample_slow ? name : "", js_ms >= g_sample_slow ? 1 : 0);   // 0: discard
            g_sample_frames = 0;
        }
        if (pf->present)
            present_ms = pf->present();
        if (mvmz_stats_due()) {
            stats_where(ctx);
#ifdef MVMZ_QJS_BELLARD
            mvmz_stats_gc(-1, JS_GetMallocSize(rt) / 1048576.0);
#endif
        }
        mvmz_stats_frame(frame_start, js_ms, present_ms);
        gc_scene_change(rt);
        gc_tex_budget(rt);
        take_shot();
        if (JS_IsFunction(ctx, g_after_frame)) {
            JSValue a = JS_NewInt32(ctx, frame);
            JSValue v = JS_Call(ctx, g_after_frame, JS_UNDEFINED, 1, &a);
            if (JS_IsException(v))
                mvmz_loop_report_exception(ctx);
            JS_FreeValue(ctx, v);
            mvmz_loop_microtasks(ctx);
        }
        frame++;
        if (!pf->paced_by_present && !cfg->virtual_clock) {
            next += FRAME_MS;
            double wait = next - mvmz_mono_ms();
            if (wait > 0) {
                struct timespec ts = {(time_t)(wait / 1000), (long)(((long long)(wait * 1e6)) % 1000000000LL)};
                nanosleep(&ts, NULL);
            } else if (wait < -100) {
                next = mvmz_mono_ms();   // far behind: no catch-up burst
            }
        }
    }
    mvmz_log("runtime: stopped after %d frames, exit code %d", frame, g_exit_code);
out:
    mvmz_workers_stop(ctx);
    report_rejections(ctx, 0);
    mvmz_audio_js_free(ctx);
    JS_FreeValue(ctx, g_after_frame);
    g_after_frame = JS_UNDEFINED;
    JS_FreeValue(ctx, g_set_pad);
    g_set_pad = JS_UNDEFINED;
    mvmz_loop_free(ctx);
    sampler_uninstall(rt);
    mvmz_webgl_set_oom_handler(NULL);
    g_gc_rt = NULL;
    JS_FreeContext(ctx);
    JS_FreeRuntime(rt);
    JS_SetDateNowFunc(NULL);
    return g_exit_code;
}
