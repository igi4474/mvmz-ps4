// Phase 1 spike: headless_run with real rendering. The game's WebGL calls go to the native binding
// (src/webgl), images are decoded with stb_image so sprites and tiles have their pixels; Canvas 2D
// stays a no-op, so canvas-backed bitmaps (window frames, text) upload as transparent textures of
// their real size. Each frame is shown on the screen and the GPU is waited for, so the frame time
// is JS + GL submission + GPU.
#include "spike/render.h"

#include <stdlib.h>

#include "gl/gl.h"
#include "gl/glctx.h"
#include "host/clock.h"
#include "host/log.h"
#include "stb/stb_image.h"
#include "stb/stb_image_write.h"
#include "webgl/webgl.h"

static double g_decode_ms, g_finish_ms;
static int g_decoded;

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
//              ms waiting for the GPU to finish the game's frame]
static JSValue h_gl_stats(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    JSValue a = JS_NewArray(ctx);
    JS_SetPropertyUint32(ctx, a, 0, JS_NewFloat64(ctx, (double)mvmz_webgl_stats.calls));
    JS_SetPropertyUint32(ctx, a, 1, JS_NewFloat64(ctx, (double)mvmz_webgl_stats.draws));
    JS_SetPropertyUint32(ctx, a, 2, JS_NewFloat64(ctx, (double)mvmz_webgl_stats.upload_px));
    JS_SetPropertyUint32(ctx, a, 3, JS_NewInt32(ctx, g_decoded));
    JS_SetPropertyUint32(ctx, a, 4, JS_NewFloat64(ctx, g_decode_ms));
    JS_SetPropertyUint32(ctx, a, 5, JS_NewFloat64(ctx, mvmz_webgl_stats.heavy_ns / 1e6));
    JS_SetPropertyUint32(ctx, a, 6, JS_NewFloat64(ctx, g_finish_ms));
    return a;
}

static int r_init(JSContext *ctx, JSValue host)
{
    g_decode_ms = 0;
    g_finish_ms = 0;
    g_decoded = 0;
    JS_SetPropertyStr(ctx, host, "decodeImage", JS_NewCFunction(ctx, h_decode_image, "decodeImage", 1));
    JS_SetPropertyStr(ctx, host, "glStats", JS_NewCFunction(ctx, h_gl_stats, "glStats", 0));
    return mvmz_webgl_init(ctx);
}

static double r_present(void)
{
    // GPU time of the game's frame first (glFinish), then the blit and the swap. Finishing after the
    // blit made every frame wait for the previous flip too: 33.3 ms per frame on PS4 (2026-12-10).
    double t0 = mvmz_mono_ms();
    glFinish();
    g_finish_ms += mvmz_mono_ms() - t0;
    int sw, sh;
    mvmz_gl_screen_size(&sw, &sh);
    mvmz_webgl_present(sw, sh);
    mvmz_gl_present();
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
