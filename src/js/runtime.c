#include "js/runtime.h"

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#ifdef __GLIBC__
#include <malloc.h>
#endif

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

// QuickJS (Bellard's) GC hooks: a collection observer for STATS and a growth threshold for the
// "scene" policy. JSC paces its own collections (JSC_logGC=1 logs them).
#if defined(MVMZ_QJS_BELLARD) && !defined(MVMZ_JS_JSC)
#define QJS_GC_HOOKS 1
#endif

static const MvmzRuntimeConfig *g_cfg;
static double g_origin;          // mono ms at start (performance.now() origin)
static double g_vnow;            // virtual clock
static int64_t g_date_anchor;    // Date.now() at start
static int g_exit_code;          // -1 running
static char g_index_dir[1024];
static char g_user_dir[PATH_MAX];
static char g_shot_pending[128];
static mjs_val g_after_frame = MJS_UNDEFINED;
static mjs_val g_set_pad = MJS_UNDEFINED;   // the prelude's I.setGamepad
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
MJS_FN(h_log)
{
    const char *s = argc ? mjs_to_cstring(ctx, argv[argc - 1]) : NULL;
    if (s) {
        mvmz_log("%s", s);
        mjs_free_cstring(ctx, s);
    }
    return MJS_UNDEFINED;
}

MJS_FN(h_now)
{
    return mjs_new_float64(ctx, rt_now());
}

// readFile(relPath, text) -> string | ArrayBuffer | null; relPath relative to the game folder
MJS_FN(h_read_file)
{
    const char *rel = argc > 0 ? mjs_to_cstring(ctx, argv[0]) : NULL;
    if (!rel)
        return MJS_EXCEPTION;
    char path[1024];
    int k = mvmz_files_resolve(rel, path, sizeof path);
    mjs_free_cstring(ctx, rel);
    if (k != 1)
        return MJS_NULL;
    size_t len;
    uint8_t *data = mvmz_read_file(path, &len);
    if (!data)
        return MJS_NULL;
    int text = argc > 1 && mjs_to_bool(ctx, argv[1]);
    mjs_val v = text ? mjs_new_string_len(ctx, (const char *)data, len) : mjs_new_array_buffer_copy(ctx, data, len);
    free(data);
    return v;
}

// realPath(relPath) -> absolute path with the real case, or null
MJS_FN(h_real_path)
{
    const char *rel = argc > 0 ? mjs_to_cstring(ctx, argv[0]) : NULL;
    if (!rel)
        return MJS_EXCEPTION;
    char path[1024];
    int k = mvmz_files_resolve(rel, path, sizeof path);
    mjs_free_cstring(ctx, rel);
    return k ? mjs_new_string(ctx, path) : MJS_NULL;
}

static int run_source(mjs_ctx *ctx, const char *src, size_t len, const char *name, int game)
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
    double t0 = mvmz_mono_ms(), compile_ms;
    int r = mjs_eval_script(ctx, src, len, name, &compile_ms);
    double t2 = mvmz_mono_ms();
    free(resolved);
    if (r)
        mvmz_loop_report_exception(ctx);
    if (game) {
        g_script_ms += t2 - t0;
        if (g_cfg->log_scripts && compile_ms >= 0)
            mvmz_log("SCRIPT %-48s %8zu bytes  compile %7.2f ms  run %7.2f ms%s", name, len, compile_ms,
                     t2 - t0 - compile_ms, r ? "  (error)" : "");
        else if (g_cfg->log_scripts)   // JSC: compiles each function when first called
            mvmz_log("SCRIPT %-48s %8zu bytes  parse+run %7.2f ms%s", name, len, t2 - t0, r ? "  (error)" : "");
    }
    return r;
}

// evalScript(relPath) -> 0 ran, 1 missing, 2 threw (the error is reported). A script that
// throws still counts as loaded for its element's load event, as in a browser.
MJS_FN(h_eval_script)
{
    const char *rel = argc > 0 ? mjs_to_cstring(ctx, argv[0]) : NULL;
    if (!rel)
        return MJS_EXCEPTION;
    char path[1024];
    int k = mvmz_files_resolve(rel, path, sizeof path);
    size_t len = 0;
    uint8_t *src = k == 1 ? mvmz_read_file(path, &len) : NULL;
    if (!src) {
        mvmz_log("script not found: %s", rel);
        mjs_free_cstring(ctx, rel);
        return mjs_new_int32(ctx, 1);
    }
    int r = run_source(ctx, (const char *)src, len, rel, 1);
    free(src);
    mjs_free_cstring(ctx, rel);
    return mjs_new_int32(ctx, r == 0 ? 0 : 2);
}

// evalSource(source, name) -> true | false (inline <script> elements)
MJS_FN(h_eval_source)
{
    size_t len;
    const char *src = argc > 0 ? mjs_to_cstring_len(ctx, &len, argv[0]) : NULL;
    if (!src)
        return MJS_EXCEPTION;
    const char *name = argc > 1 ? mjs_to_cstring(ctx, argv[1]) : NULL;
    int r = run_source(ctx, src, len, name ? name : "inline", 1);
    mjs_free_cstring(ctx, src);
    if (name)
        mjs_free_cstring(ctx, name);
    return mjs_new_bool(ctx, r == 0);
}

MJS_FN(h_storage_load)
{
    if (!g_cfg->storage_file)
        return MJS_NULL;
    size_t len;
    uint8_t *data = mvmz_read_file(g_cfg->storage_file, &len);
    if (!data)
        return MJS_NULL;
    mjs_val v = mjs_new_string_len(ctx, (const char *)data, len);
    free(data);
    return v;
}

// storageSave(json): temp file + fsync + rename, so a crash never leaves half a file
MJS_FN(h_storage_save)
{
    if (!g_cfg->storage_file)
        return MJS_FALSE;
    size_t len;
    const char *s = argc ? mjs_to_cstring_len(ctx, &len, argv[0]) : NULL;
    if (!s)
        return MJS_EXCEPTION;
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
    mjs_free_cstring(ctx, s);
    return mjs_new_bool(ctx, ok);
}

MJS_FN(h_exit)
{
    int code = 0;
    if (argc)
        mjs_to_int32(ctx, &code, argv[0]);
    if (g_exit_code < 0)
        g_exit_code = code;
    return MJS_UNDEFINED;
}

// shot(name): PNG of this frame, written after it is drawn (test API; needs a shot folder)
// gc(): a full collection now (tests: finalizers of dropped native objects)
MJS_FN(h_gc)
{
    mjs_run_gc(ctx);
    return MJS_UNDEFINED;
}

// STATS: what MV/MZ shows (scene, map id, player tile, events, the map's display name), so slow
// stretches in a console log can be found again on the PC
static void stats_where(mjs_ctx *ctx)
{
    static const char src[] =
        "(()=>{try{const S=globalThis.SceneManager,s=S&&S._scene;if(!s)return'';let r=s.constructor.name;"
        "const m=globalThis.$gameMap,p=globalThis.$gamePlayer;"
        "if(m&&m._mapId&&r==='Scene_Map')r+=' map '+m._mapId+(p?' ('+p.x+','+p.y+')':'')+' '+m.events().length+' events'"
        "+(m.displayName&&m.displayName()?' \\''+String(m.displayName()).slice(0,40)+'\\'':'');"
        "return r}catch(e){return''}})()";
    mjs_val v = mjs_eval(ctx, src, sizeof src - 1, "<stats>");
    const char *w = mjs_is_string(v) ? mjs_to_cstring(ctx, v) : NULL;
    mvmz_stats_set_where(w);
    if (w)
        mjs_free_cstring(ctx, w);
    mjs_free(ctx, v);
}

// ---- MVMZ_MEM_LOG=N: every N frames, where the memory is (malloc in use, the JS heap and what
// its collector counts outside it, live textures); to compare the engines' memory over a run
static int g_mem_log;

#ifdef MVMZ_JS_JSC
size_t mjs_jsc_protected_count(mjs_ctx *ctx);
#endif
#ifdef MVMZ_PS4
double mvmz_ps4_mi_allocated_mb(void);   // alloc_check.c: mimalloc's allocated bytes now
#endif
static int g_mem_log_gc;   // MVMZ_MEM_LOG_GC=1: a full collection first, to see what is live

static double malloc_in_use_mb(void)
{
#ifdef __GLIBC__
    struct mallinfo2 mi = mallinfo2();
    return (mi.uordblks + mi.hblkhd) / 1048576.0;
#elif defined(MVMZ_PS4)
    return mvmz_ps4_mi_allocated_mb();
#else
    return -1;
#endif
}

// ---- JSC: a malloc budget (MVMZ_JSC_MALLOC_GC=<MB>). The Baseline JIT leaves garbage in malloc
// that JSC does not count (run L: with the JIT off JSC's malloc matches QuickJS's; with it, +100 to
// +300 MB until a full collection), and on a map JSC allocates so little in its own heap that it
// seldom collects. When malloc has grown by the budget since the last such collection, a full
// collection is started on JSC's collector thread (concurrent: the game thread goes on).
#ifdef MVMZ_JS_JSC
void mjs_jsc_collect_async(mjs_ctx *ctx);
void mjs_jsc_idle(mjs_ctx *ctx, double ms);

// MVMZ_JSC_IDLE=<ms>: JSC's idle-time work (collections it estimates will fit, then sweeping)
// before present, for at most <ms> and only in what is left of the frame's 16.7 ms after the JS
// and a reserve for present's own work (MVMZ_JSC_IDLE_RESERVE, 4 ms)
static double g_idle_cap, g_idle_reserve = 4, g_idle_sum, g_idle_max;
static int g_idle_n, g_idle_skipped;

static void jsc_idle(mjs_ctx *ctx, double js_ms, int frame)
{
    if (g_idle_cap <= 0)
        return;
    double budget = 16.67 - js_ms - g_idle_reserve;
    if (budget > g_idle_cap)
        budget = g_idle_cap;
    if (budget < 0.5) {
        g_idle_skipped++;
    } else {
        double t0 = mvmz_mono_ms();
        mjs_jsc_idle(ctx, budget);
        double dt = mvmz_mono_ms() - t0;
        g_idle_sum += dt;
        g_idle_n++;
        if (dt > g_idle_max)
            g_idle_max = dt;
    }
    if (frame % 600 == 599) {
        mvmz_log("jsc idle: %d frames, mean %.2f ms, max %.2f ms, %d frames without room", g_idle_n,
                 g_idle_n ? g_idle_sum / g_idle_n : 0, g_idle_max, g_idle_skipped);
        g_idle_sum = g_idle_max = 0;
        g_idle_n = g_idle_skipped = 0;
    }
}
static double g_malloc_gc_mb, g_malloc_base = -1;
static int g_malloc_gc_frame = -1000000, g_malloc_gcs;

static void malloc_budget(mjs_ctx *ctx, int frame)
{
    if (g_malloc_gc_mb <= 0 || frame % 30)
        return;
    double m = malloc_in_use_mb();
    if (m < 0)
        return;
    if (frame - g_malloc_gc_frame < 120) {   // a collection is under way: the base is the lowest since
        if (m < g_malloc_base)
            g_malloc_base = m;
        return;
    }
    if (g_malloc_base < 0 || m < g_malloc_base)
        g_malloc_base = m;
    if (m > g_malloc_base + g_malloc_gc_mb) {
        g_malloc_gcs++;
        if (g_malloc_gcs <= 20 || g_malloc_gcs % 20 == 0)
            mvmz_log("gc: malloc %.0f MB, %.0f over the base: concurrent full collection %d (frame %d)", m,
                     m - g_malloc_base, g_malloc_gcs, frame);
        mjs_jsc_collect_async(ctx);
        g_malloc_gc_frame = frame;
        g_malloc_base = m;
    }
}
#endif

static void mem_log(mjs_ctx *ctx, int frame)
{
    double gc_ms = -1;
    if (g_mem_log_gc) {
        double t0 = mvmz_mono_ms();
        mjs_run_gc(ctx);
        gc_ms = mvmz_mono_ms() - t0;
    }
    double heap = mjs_heap_bytes(ctx) / 1048576.0, extra = mjs_heap_extra_bytes(ctx) / 1048576.0;
    double tex = mvmz_webgl_stats.tex_live / 1048576.0, mall = malloc_in_use_mb();
    long prot = -1;
#ifdef MVMZ_JS_JSC
    prot = (long)mjs_jsc_protected_count(ctx);
#endif
    mvmz_log("MEM frame %d: malloc in use %.1f MB | JS heap %.1f MB, extra %.1f MB | textures %.1f MB (%u) | "
             "2D surfaces %ld | protected %ld%s",
             frame, mall, heap, extra, tex, mvmz_webgl_stats.tex_live_n, (long)mvmz_c2d_stats.surfaces, prot,
             gc_ms >= 0 ? " | after a full GC" : "");
}

// ---- JS collections: STATS see every automatic one; policy "scene" (mvmz_runtime_set_gc_policy)
// lets the heap grow further between automatic collections and collects at a scene change after
// a fade-out (the screen is black while the new scene loads) instead of in the middle of play.
static int g_gc_policy;          // MVMZ_GC_*
static int g_gc_at_frame_end;    // a scene changed behind a fade-out this frame

void mvmz_runtime_set_gc_policy(int policy)
{
    g_gc_policy = policy;
}

#ifdef QJS_GC_HOOKS
static double g_gc_t0;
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
static mjs_ctx *g_gc_ctx;
static uint64_t g_tex_next = (uint64_t)192 << 20;   // MVMZ_TEX_BUDGET_MB
static uint64_t g_tex_budget = (uint64_t)192 << 20;

static void gc_tex_oom(void)
{
    if (!g_gc_ctx)
        return;
    double t0 = mvmz_mono_ms();
    mjs_run_gc(g_gc_ctx);
    mvmz_log("gc: GL out of memory, collected in %.1f ms", mvmz_mono_ms() - t0);
}

static void gc_tex_budget(mjs_ctx *ctx)
{
    if (g_gc_policy != MVMZ_GC_SCENE || mvmz_webgl_stats.tex_live < g_tex_next)
        return;
    double t0 = mvmz_mono_ms(), before = mvmz_webgl_stats.tex_live / 1048576.0;
    mjs_run_gc(ctx);
#ifdef QJS_GC_HOOKS
    gc_threshold(JS_GetRuntime(ctx));
#endif
    uint64_t after = mvmz_webgl_stats.tex_live, more = (uint64_t)64 << 20;
    // the next check waits for 64 MB more than what stayed alive (in use), at least the budget
    g_tex_next = after + more > g_tex_budget ? after + more : g_tex_budget;
    mvmz_log("gc: textures %.0f MB live, over %.0f MB: collected in %.1f ms, %.0f MB live now", before,
             g_tex_budget / 1048576.0, mvmz_mono_ms() - t0, after / 1048576.0);
}

static void gc_scene_change(mjs_ctx *ctx)
{
    if (!g_gc_at_frame_end)
        return;
    g_gc_at_frame_end = 0;
    if (g_gc_policy != MVMZ_GC_SCENE)
        return;
    double t0 = mvmz_mono_ms();
    mjs_run_gc(ctx);
#ifdef QJS_GC_HOOKS
    gc_threshold(JS_GetRuntime(ctx));
    mvmz_log("gc: scene change, %.1f ms, heap %.1f MB", mvmz_mono_ms() - t0,
             JS_GetMallocSize(JS_GetRuntime(ctx)) / 1048576.0);
#else
    mvmz_log("gc: scene change, %.1f ms", mvmz_mono_ms() - t0);
#endif
}

MJS_FN(h_scene_faded)
{
    g_gc_at_frame_end = 1;
    return MJS_UNDEFINED;
}

// ---- sampling profiler (MVMZ_SAMPLE=ms, PC): test API sampleReport(name) logs the table of the
// frames since the previous report and starts a new one
static int g_sample_frames;
static double g_sample_slow;   // MVMZ_SAMPLE_SLOW=ms: a table for each frame with at least ms of JS only

MJS_FN(h_sample_report)
{
    const char *name = argc ? mjs_to_cstring(ctx, argv[0]) : NULL;
    sampler_report(name ? name : "report", g_sample_frames);
    if (name)
        mjs_free_cstring(ctx, name);
    g_sample_frames = 0;
    return MJS_UNDEFINED;
}

// menu "When behind": at most this many game updates per rendered frame (0 = the engine's rule)
static volatile int g_max_updates;
void mvmz_runtime_set_max_updates(int n)
{
    g_max_updates = n > 0 ? n : 0;
}

MJS_FN(h_max_updates)
{
    return mjs_new_int32(ctx, g_max_updates);
}

MJS_FN(h_real_now)
{
    return mjs_new_float64(ctx, mvmz_mono_ms());   // real ms, also under --virtual-clock (benchmarks)
}

MJS_FN(h_gl_time)
{
    return mjs_new_float64(ctx, mvmz_webgl_time(NULL));   // ms inside WebGL methods (MVMZ_GL_TIME=1)
}

MJS_FN(h_shot)
{
    if (!g_cfg->shot_dir)
        return MJS_FALSE;
    const char *s = argc ? mjs_to_cstring(ctx, argv[0]) : NULL;
    if (!s)
        return MJS_EXCEPTION;
    snprintf(g_shot_pending, sizeof g_shot_pending, "%s", s);
    for (char *c = g_shot_pending; *c; c++)
        if (*c == '/' || *c == '\\')
            *c = '_';
    mjs_free_cstring(ctx, s);
    return MJS_TRUE;
}

MJS_FN(h_set_after_frame)
{
    mjs_unkeep(ctx, g_after_frame);
    g_after_frame = argc ? mjs_keep(ctx, argv[0]) : MJS_UNDEFINED;
    return MJS_UNDEFINED;
}

MJS_FN(h_mem)
{
    double used = (double)mjs_heap_bytes(ctx);
    mjs_val o = mjs_new_object(ctx);
    mjs_set_property_str(ctx, o, "heapUsed", mjs_new_float64(ctx, used));
    mjs_set_property_str(ctx, o, "heapTotal", mjs_new_float64(ctx, used));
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
static mjs_val g_rej_promise[MAX_REJECTIONS], g_rej_reason[MAX_REJECTIONS];   // kept (mjs_keep)
static int g_nrej;

static void promise_rejection_tracker(mjs_ctx *ctx, mjs_val promise, mjs_val reason, int is_handled)
{
    if (is_handled) {
        for (int i = 0; i < g_nrej; i++)
            if (mjs_same_object(g_rej_promise[i], promise)) {
                mjs_unkeep(ctx, g_rej_promise[i]);
                mjs_unkeep(ctx, g_rej_reason[i]);
                g_rej_promise[i] = g_rej_promise[--g_nrej];
                g_rej_reason[i] = g_rej_reason[g_nrej];
                break;
            }
        return;
    }
    if (g_nrej < MAX_REJECTIONS) {
        g_rej_promise[g_nrej] = mjs_keep(ctx, promise);
        g_rej_reason[g_nrej++] = mjs_keep(ctx, reason);
    }
}

static void report_rejections(mjs_ctx *ctx, int log)
{
    for (int i = 0; i < g_nrej; i++) {
        mjs_val reason = g_rej_reason[i];
        if (log) {
            const char *s = mjs_to_cstring(ctx, reason);
            if (!s)
                mjs_free(ctx, mjs_get_exception(ctx));   // a reason whose toString throws
            mjs_val st = mjs_is_error(ctx, reason) ? mjs_get_property_str(ctx, reason, "stack") : MJS_UNDEFINED;
            const char *stack = mjs_is_string(st) ? mjs_to_cstring(ctx, st) : NULL;
            int dup = stack && s && strstr(stack, s) != NULL;
            mvmz_log("[uncaught in promise] %s%s%s", dup ? "" : s ? s : "?", stack && !dup ? "\n" : "", stack ? stack : "");
            if (stack)
                mjs_free_cstring(ctx, stack);
            mjs_free(ctx, st);
            if (s)
                mjs_free_cstring(ctx, s);
        }
        mjs_unkeep(ctx, g_rej_promise[i]);
        mjs_unkeep(ctx, g_rej_reason[i]);
    }
    g_nrej = 0;
}

static void install_host(mjs_ctx *ctx, mjs_val host)
{
    mjs_set_property_str(ctx, host, "log", mjs_new_function(ctx, h_log, "log", 2));
    mjs_set_property_str(ctx, host, "now", mjs_new_function(ctx, h_now, "now", 0));
    mjs_set_property_str(ctx, host, "readFile", mjs_new_function(ctx, h_read_file, "readFile", 2));
    mjs_set_property_str(ctx, host, "realPath", mjs_new_function(ctx, h_real_path, "realPath", 1));
    mjs_set_property_str(ctx, host, "evalScript", mjs_new_function(ctx, h_eval_script, "evalScript", 1));
    mjs_set_property_str(ctx, host, "evalSource", mjs_new_function(ctx, h_eval_source, "evalSource", 2));
    mjs_set_property_str(ctx, host, "storageLoad", mjs_new_function(ctx, h_storage_load, "storageLoad", 0));
    mjs_set_property_str(ctx, host, "storageSave", mjs_new_function(ctx, h_storage_save, "storageSave", 1));
    mjs_set_property_str(ctx, host, "exit", mjs_new_function(ctx, h_exit, "exit", 1));
    mjs_set_property_str(ctx, host, "shot", mjs_new_function(ctx, h_shot, "shot", 1));
    mjs_set_property_str(ctx, host, "gc", mjs_new_function(ctx, h_gc, "gc", 0));
    mjs_set_property_str(ctx, host, "realNow", mjs_new_function(ctx, h_real_now, "realNow", 0));
    mjs_set_property_str(ctx, host, "sampleReport", mjs_new_function(ctx, h_sample_report, "sampleReport", 1));
    mjs_set_property_str(ctx, host, "maxUpdates", mjs_new_function(ctx, h_max_updates, "maxUpdates", 0));
    mjs_set_property_str(ctx, host, "sceneFaded", mjs_new_function(ctx, h_scene_faded, "sceneFaded", 0));
    mjs_set_property_str(ctx, host, "glTime", mjs_new_function(ctx, h_gl_time, "glTime", 0));
    mjs_set_property_str(ctx, host, "setAfterFrame", mjs_new_function(ctx, h_set_after_frame, "setAfterFrame", 1));
    mjs_set_property_str(ctx, host, "memoryUsage", mjs_new_function(ctx, h_mem, "memoryUsage", 0));
#ifdef MVMZ_PS4
    mjs_set_property_str(ctx, host, "platform", mjs_new_string(ctx, "ps4"));
#else
    mjs_set_property_str(ctx, host, "platform", mjs_new_string(ctx, "pc"));
#endif
    mjs_set_property_str(ctx, host, "gameDir", mjs_new_string(ctx, g_index_dir));
    mjs_set_property_str(ctx, host, "userDir", mjs_new_string(ctx, g_user_dir));
    mjs_set_property_str(ctx, host, "engine", mjs_new_string(ctx, mjs_engine_name()));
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
static void feed_pads(mjs_ctx *ctx, const MvmzPlatform *pf)
{
    if (!pf->pads || !mjs_is_function(ctx, g_set_pad))
        return;
    MvmzPad pads[4];
    memset(pads, 0, sizeof pads);
    pf->pads(pads);
    for (int i = 0; i < 4; i++) {
        if (!memcmp(&pads[i], &g_pads_sent[i], sizeof pads[i]))
            continue;
        g_pads_sent[i] = pads[i];
        mjs_val args[3] = {mjs_new_int32(ctx, i), mjs_new_string(ctx, pads[i].id), MJS_NULL};
        if (pads[i].connected) {
            mjs_val st = mjs_new_object(ctx), b = mjs_new_array(ctx), a = mjs_new_array(ctx);
            for (int k = 0; k < 17; k++)
                mjs_set_property_uint32(ctx, b, k, mjs_new_float64(ctx, pads[i].buttons[k]));
            for (int k = 0; k < 4; k++)
                mjs_set_property_uint32(ctx, a, k, mjs_new_float64(ctx, pads[i].axes[k]));
            mjs_set_property_str(ctx, st, "buttons", b);
            mjs_set_property_str(ctx, st, "axes", a);
            args[2] = st;
        }
        mjs_val r = mjs_call(ctx, g_set_pad, MJS_UNDEFINED, 3, args);
        if (mjs_is_exception(r))
            mvmz_loop_report_exception(ctx);
        mjs_free(ctx, r);
        for (int k = 0; k < 3; k++)
            mjs_free(ctx, args[k]);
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

    mjs_ctx *ctx = mvmz_js_new_engine();
    if (!ctx) {
        mvmz_log("runtime: cannot create the JS engine");
        return 1;
    }
    mjs_enter(ctx);   // set-up; the loop takes it for each frame's JS (mjs_enter)
    g_origin = mvmz_mono_ms();
    g_vnow = 0;
    g_date_anchor = mvmz_date_now_ms();
    mjs_set_date_now(rt_date_now);
    mjs_set_rejection_tracker(ctx, promise_rejection_tracker);
    mvmz_log("runtime: %s, game %s%s", mjs_engine_name(), g_index_dir, cfg->virtual_clock ? ", virtual clock" : "");
    g_mem_log = getenv("MVMZ_MEM_LOG") ? atoi(getenv("MVMZ_MEM_LOG")) : 0;
#ifdef MVMZ_JS_JSC
    // on by default (run M, docs/JSC-STUDY.md §14.7); 0 turns either off
    g_malloc_gc_mb = getenv("MVMZ_JSC_MALLOC_GC") ? atof(getenv("MVMZ_JSC_MALLOC_GC")) : 32;
    g_malloc_base = -1;
    g_malloc_gc_frame = -1000000;
    g_malloc_gcs = 0;
    g_idle_cap = getenv("MVMZ_JSC_IDLE") ? atof(getenv("MVMZ_JSC_IDLE")) : 4;
    g_idle_reserve = getenv("MVMZ_JSC_IDLE_RESERVE") ? atof(getenv("MVMZ_JSC_IDLE_RESERVE")) : 4;
    g_idle_sum = g_idle_max = 0;
    g_idle_n = g_idle_skipped = 0;
#endif
    g_mem_log_gc = getenv("MVMZ_MEM_LOG_GC") && atoi(getenv("MVMZ_MEM_LOG_GC")) > 0;
    if (sampler_install(ctx) && getenv("MVMZ_SAMPLE_SLOW"))   // MVMZ_SAMPLE set
        g_sample_slow = atof(getenv("MVMZ_SAMPLE_SLOW"));
    if (mvmz_webgl_init(ctx) != 0) {
        mvmz_log("runtime: WebGL init failed");
        mjs_leave(ctx);
        mjs_free_engine(ctx);
        return 1;
    }

    mjs_val global = mjs_get_global(ctx);
    mjs_val host = mjs_new_object(ctx);
    install_host(ctx, host);
    mjs_val host_keep = mjs_keep(ctx, host);
    // the prelude takes __mvmz into its closures and deletes the global
    mjs_set_property_str(ctx, global, "__mvmz", host);
    double tp = mvmz_mono_ms();
    for (const MvmzPreludeFile *f = mvmz_prelude_files; f->name; f++) {
        if (mvmz_js_eval(ctx, f->src, f->len, f->name) != 0) {
            mvmz_log("runtime: prelude %s failed", f->name);
            mjs_free(ctx, global);
            mjs_unkeep(ctx, host_keep);
            g_exit_code = 1;
            goto out;
        }
    }
    mvmz_log("runtime: prelude ready in %.1f ms", mvmz_mono_ms() - tp);
    mjs_val set_pad = mjs_get_property_str(ctx, host_keep, "setGamepad");
    g_set_pad = mjs_keep(ctx, set_pad);
    mjs_free(ctx, set_pad);
    memset(g_pads_sent, 0, sizeof g_pads_sent);
    for (int i = 0; i < 8 && cfg->test_scripts[i]; i++) {
        if (mvmz_js_eval_file(ctx, cfg->test_scripts[i]) != 0) {
            mvmz_log("runtime: test script %s failed", cfg->test_scripts[i]);
            mjs_free(ctx, global);
            mjs_unkeep(ctx, host_keep);
            g_exit_code = 1;
            goto out;
        }
    }
    mjs_val boot = mjs_get_property_str(ctx, global, "__mvmzBoot");
    mjs_free(ctx, global);
    mjs_unkeep(ctx, host_keep);
    double tb = mvmz_mono_ms();
    mjs_val r = mjs_call(ctx, boot, MJS_UNDEFINED, 0, NULL);
    mjs_free(ctx, boot);
    if (mjs_is_exception(r)) {
        mvmz_js_log_exception(ctx);
        g_exit_code = 1;
    }
    mjs_free(ctx, r);
    mvmz_loop_microtasks(ctx);
    mvmz_log("runtime: index.html scripts ran in %.1f ms (game scripts %.1f ms)", mvmz_mono_ms() - tb, g_script_ms);

    int frame = 0;
    double next = mvmz_mono_ms();
    mvmz_stats_init(cfg->stats_interval);
    if (getenv("MVMZ_GC") && !strcmp(getenv("MVMZ_GC"), "scene"))
        g_gc_policy = MVMZ_GC_SCENE;
#ifdef QJS_GC_HOOKS
    JS_SetGCObserver(gc_observer);
    gc_threshold(JS_GetRuntime(ctx));
#endif
    if (getenv("MVMZ_TEX_BUDGET_MB"))
        g_tex_budget = g_tex_next = (uint64_t)atoi(getenv("MVMZ_TEX_BUDGET_MB")) << 20;
    g_gc_ctx = ctx;
    mvmz_webgl_set_oom_handler(gc_tex_oom);
    if (g_gc_policy == MVMZ_GC_SCENE)
        mvmz_log("gc: policy scene (collect at scene changes after a fade-out, and when textures pass %.0f MB; heap "
                 "may double between collections)",
                 g_tex_budget / 1048576.0);
    mjs_leave(ctx);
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
        mjs_enter(ctx);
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
        mjs_leave(ctx);   // JSC: pending microtasks run here; its collector may go on while we wait
#ifdef MVMZ_JS_JSC
        jsc_idle(ctx, mvmz_mono_ms() - frame_start, frame);
#endif
        if (pf->present)
            present_ms = pf->present();
        mjs_enter(ctx);
        if (mvmz_stats_due()) {
            stats_where(ctx);
#ifdef QJS_GC_HOOKS
            mvmz_stats_gc(-1, JS_GetMallocSize(JS_GetRuntime(ctx)) / 1048576.0);
#elif defined(MVMZ_JS_JSC)
            mvmz_stats_gc(-1, mjs_heap_bytes(ctx) / 1048576.0);
#endif
        }
        if (g_mem_log > 0 && frame % g_mem_log == 0)
            mem_log(ctx, frame);
#ifdef MVMZ_JS_JSC
        malloc_budget(ctx, frame);
#endif
        mvmz_stats_frame(frame_start, js_ms, present_ms);
        gc_scene_change(ctx);
        gc_tex_budget(ctx);
        take_shot();
        if (mjs_is_function(ctx, g_after_frame)) {
            mjs_val a = mjs_new_int32(ctx, frame);
            mjs_val v = mjs_call(ctx, g_after_frame, MJS_UNDEFINED, 1, &a);
            if (mjs_is_exception(v))
                mvmz_loop_report_exception(ctx);
            mjs_free(ctx, v);
            mvmz_loop_microtasks(ctx);
        }
        mjs_leave(ctx);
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
    mjs_enter(ctx);
out:   // with the engine entered
    mvmz_workers_stop(ctx);
    report_rejections(ctx, 0);
    mvmz_audio_js_free(ctx);
    mjs_unkeep(ctx, g_after_frame);
    g_after_frame = MJS_UNDEFINED;
    mjs_unkeep(ctx, g_set_pad);
    g_set_pad = MJS_UNDEFINED;
    mvmz_loop_free(ctx);
    sampler_uninstall();
    mvmz_webgl_set_oom_handler(NULL);
    g_gc_ctx = NULL;
    mjs_leave(ctx);
    mjs_free_engine(ctx);
    mjs_set_date_now(NULL);
    return g_exit_code;
}
