// Phase 1 spike: headless_run with real rendering. The game's WebGL calls go to the native binding
// (src/webgl), images are decoded with stb_image so sprites and tiles have their pixels; Canvas 2D
// stays a no-op, so canvas-backed bitmaps (window frames, text) upload as transparent textures of
// their real size. Each frame is shown on the screen. The GPU is not waited for (a glFinish before
// the swap cost a whole extra flip on Piglet, PS4 run 2): GPU time per frame comes from
// GL_EXT_disjoint_timer_query when the GL has it, read a few frames late so it never stalls.
#include "spike/render.h"

#include <stdlib.h>

#include "gl/gl.h"
#include "gl/glctx.h"
#include "host/clock.h"
#include "host/log.h"
#include "stb/stb_image.h"
#include "stb/stb_image_write.h"
#include "webgl/webgl.h"

static double g_decode_ms, g_gpu_ms;
static int g_decoded;

// GL_EXT_disjoint_timer_query (declared here: not every gl2ext.h has it)
#define Q_TIME_ELAPSED 0x88BF
#define Q_RESULT 0x8866
#define Q_RESULT_AVAILABLE 0x8867
#define Q_GPU_DISJOINT 0x8FBB
typedef void (*PfnGenQueries)(GLsizei, GLuint *);
typedef void (*PfnBeginQuery)(GLenum, GLuint);
typedef void (*PfnEndQuery)(GLenum);
typedef void (*PfnGetQueryObjectuiv)(GLuint, GLenum, GLuint *);
typedef void (*PfnGetQueryObjectui64v)(GLuint, GLenum, uint64_t *);
static PfnGenQueries q_gen;
static PfnBeginQuery q_begin;
static PfnEndQuery q_end;
static PfnGetQueryObjectuiv q_getuiv;
static PfnGetQueryObjectui64v q_getui64v;
#define NQ 4
static GLuint g_q[NQ];
static int g_q_have, g_q_next, g_q_pending[NQ], g_q_active;

static void timer_init(void)
{
    g_q_have = 0;
    g_q_active = 0;
    if (!mvmz_gl_has_extension("GL_EXT_disjoint_timer_query"))
        return;
    q_gen = (PfnGenQueries)mvmz_gl_proc("glGenQueriesEXT");
    q_begin = (PfnBeginQuery)mvmz_gl_proc("glBeginQueryEXT");
    q_end = (PfnEndQuery)mvmz_gl_proc("glEndQueryEXT");
    q_getuiv = (PfnGetQueryObjectuiv)mvmz_gl_proc("glGetQueryObjectuivEXT");
    q_getui64v = (PfnGetQueryObjectui64v)mvmz_gl_proc("glGetQueryObjectui64vEXT");
    if (!q_gen || !q_begin || !q_end || !q_getuiv || !q_getui64v)
        return;
    q_gen(NQ, g_q);
    for (int i = 0; i < NQ; i++)
        g_q_pending[i] = 0;
    g_q_next = 0;
    g_q_have = 1;
    q_begin(Q_TIME_ELAPSED, g_q[g_q_next]);
    g_q_active = 1;
}

// Ends the running query (the frame just submitted), collects finished ones, starts the next.
// The query covers one frame's GPU work, the game's draws and the blit, but not the swap (which
// waits for the flip): it ends after the blit and the next one begins after the swap.
static void timer_end(void)
{
    if (!g_q_have)
        return;
    if (g_q_active) {
        q_end(Q_TIME_ELAPSED);
        g_q_active = 0;
        g_q_pending[g_q_next] = 1;
        g_q_next = (g_q_next + 1) % NQ;
    }
    for (int i = 0; i < NQ; i++) {
        if (!g_q_pending[i])
            continue;
        GLuint avail = 0;
        q_getuiv(g_q[i], Q_RESULT_AVAILABLE, &avail);
        if (!avail)
            continue;
        uint64_t ns = 0;
        q_getui64v(g_q[i], Q_RESULT, &ns);
        g_q_pending[i] = 0;
        GLint disjoint = 0;
        glGetIntegerv(Q_GPU_DISJOINT, &disjoint);
        if (!disjoint)
            g_gpu_ms += ns / 1e6;
    }
}

static void timer_begin(void)
{
    if (!g_q_have)
        return;
    if (g_q_pending[g_q_next]) {   // all queries in flight: skip this frame rather than wait
        g_q_active = 0;
        return;
    }
    q_begin(Q_TIME_ELAPSED, g_q[g_q_next]);
    g_q_active = 1;
}

// stb_image allocates with malloc (STBI_MALLOC default)
static void *realloc_stb(JSRuntime *rt, void *opaque, void *ptr, size_t size)
{
    if (!size) {
        free(ptr);
        return NULL;
    }
    return realloc(ptr, size);
}

// decodeImage(ArrayBuffer) -> {width, height, rgba: ArrayBuffer (straight alpha)} or null
static JSValue h_decode_image(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    size_t len;
    uint8_t *data = argc ? JS_GetArrayBuffer(ctx, &len, argv[0]) : NULL;
    if (!data) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        return JS_NULL;
    }
    double t0 = mvmz_mono_ms();
    int w, h, comp;
    stbi_uc *px = stbi_load_from_memory(data, (int)len, &w, &h, &comp, 4);
    g_decode_ms += mvmz_mono_ms() - t0;
    if (!px) {
        mvmz_log("render: image decode failed: %s", stbi_failure_reason());
        return JS_NULL;
    }
    g_decoded++;
    JSValue o = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, o, "width", JS_NewInt32(ctx, w));
    JS_SetPropertyStr(ctx, o, "height", JS_NewInt32(ctx, h));
    JS_SetPropertyStr(ctx, o, "rgba", JS_NewArrayBuffer(ctx, px, (size_t)w * h * 4, 0, realloc_stb, NULL, false));
    return o;
}

// glStats() -> [webgl calls, draws, uploaded pixels, images decoded, decode ms, ms in heavy GL calls,
//              GPU ms (timer queries, -1 without them), buffer re-allocations, re-allocated bytes]
static JSValue h_gl_stats(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    JSValue a = JS_NewArray(ctx);
    JS_SetPropertyUint32(ctx, a, 0, JS_NewFloat64(ctx, (double)mvmz_webgl_stats.calls));
    JS_SetPropertyUint32(ctx, a, 1, JS_NewFloat64(ctx, (double)mvmz_webgl_stats.draws));
    JS_SetPropertyUint32(ctx, a, 2, JS_NewFloat64(ctx, (double)mvmz_webgl_stats.upload_px));
    JS_SetPropertyUint32(ctx, a, 3, JS_NewInt32(ctx, g_decoded));
    JS_SetPropertyUint32(ctx, a, 4, JS_NewFloat64(ctx, g_decode_ms));
    JS_SetPropertyUint32(ctx, a, 5, JS_NewFloat64(ctx, mvmz_webgl_stats.heavy_ns / 1e6));
    JS_SetPropertyUint32(ctx, a, 6, JS_NewFloat64(ctx, g_q_have ? g_gpu_ms : -1));
    JS_SetPropertyUint32(ctx, a, 7, JS_NewFloat64(ctx, (double)mvmz_webgl_stats.realloc_n));
    JS_SetPropertyUint32(ctx, a, 8, JS_NewFloat64(ctx, (double)mvmz_webgl_stats.realloc_bytes));
    return a;
}

static int r_init(JSContext *ctx, JSValue host)
{
    g_decode_ms = 0;
    g_gpu_ms = 0;
    g_decoded = 0;
    JS_SetPropertyStr(ctx, host, "decodeImage", JS_NewCFunction(ctx, h_decode_image, "decodeImage", 1));
    JS_SetPropertyStr(ctx, host, "glStats", JS_NewCFunction(ctx, h_gl_stats, "glStats", 0));
    int rc = mvmz_webgl_init(ctx);
    if (!rc)
        timer_init();
    mvmz_log("render: GPU timer queries %s", g_q_have ? "on" : "not available");
    return rc;
}

static double r_present(void)
{
    double t0 = mvmz_mono_ms();
    mvmz_webgl_check_errors("during the frame");
    int sw, sh;
    mvmz_gl_screen_size(&sw, &sh);
    mvmz_webgl_present(sw, sh);
    timer_end();
    mvmz_gl_present();
    timer_begin();
    return mvmz_mono_ms() - t0;
}

static void r_shot(const char *path)
{
    int w, h;
    uint8_t *px = mvmz_webgl_read_frame(&w, &h);
    if (!px)
        return;
    // the canvas is opaque on the page: drop alpha so the PNG looks like the screen
    for (size_t i = 3; i < (size_t)w * h * 4; i += 4)
        px[i] = 255;
    if (stbi_write_png(path, w, h, 4, px, w * 4))
        mvmz_log("render: screenshot %s (%dx%d)", path, w, h);
    else
        mvmz_log("render: cannot write %s", path);
    free(px);
}

const HeadlessRenderer *render_renderer(const char *shot_dir)
{
    static HeadlessRenderer r;
    r.init = r_init;
    r.present = r_present;
    r.shot = r_shot;
    r.shot_dir = shot_dir;
    return &r;
}
