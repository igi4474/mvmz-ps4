#include "media/image.h"

#include <stdint.h>
#include <stdlib.h>

#include "host/clock.h"
#include "host/log.h"
#include "stb/stb_image.h"
#include "stb/stb_image_write.h"

MvmzImageStats mvmz_image_stats;

// stb_image allocates with malloc (STBI_MALLOC default)
static void *realloc_stb(JSRuntime *rt, void *opaque, void *ptr, size_t size)
{
    if (!size) {
        free(ptr);
        return NULL;
    }
    return realloc(ptr, size);
}

static JSValue i_decode(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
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
    mvmz_image_stats.decode_ms += mvmz_mono_ms() - t0;
    if (!px) {
        mvmz_log("image: decode failed: %s", stbi_failure_reason());
        return JS_NULL;
    }
    // premultiplied, as browsers keep decoded images: canvas draws it as is, and WebGL uploads
    // with UNPACK_PREMULTIPLY_ALPHA (what PIXI asks for) copy it unchanged
    for (size_t i = 0; i < (size_t)w * h * 4; i += 4) {
        unsigned a = px[i + 3];
        if (a != 255) {
            for (int k = 0; k < 3; k++) {
                unsigned x = px[i + k] * a + 128;
                px[i + k] = (stbi_uc)((x + (x >> 8)) >> 8);
            }
        }
    }
    mvmz_image_stats.decoded++;
    JSValue o = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, o, "width", JS_NewInt32(ctx, w));
    JS_SetPropertyStr(ctx, o, "height", JS_NewInt32(ctx, h));
    JS_SetPropertyStr(ctx, o, "rgba", JS_NewArrayBuffer(ctx, px, (size_t)w * h * 4, 0, realloc_stb, NULL, 0));
    return o;
}

static JSValue i_size(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    size_t len;
    uint8_t *data = argc ? JS_GetArrayBuffer(ctx, &len, argv[0]) : NULL;
    if (!data) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        return JS_NULL;
    }
    int w, h, comp;
    if (!stbi_info_from_memory(data, (int)len, &w, &h, &comp))
        return JS_NULL;
    JSValue a = JS_NewArray(ctx);
    JS_SetPropertyUint32(ctx, a, 0, JS_NewInt32(ctx, w));
    JS_SetPropertyUint32(ctx, a, 1, JS_NewInt32(ctx, h));
    return a;
}

void mvmz_image_install(JSContext *ctx, JSValue host)
{
    JS_SetPropertyStr(ctx, host, "decodeImage", JS_NewCFunction(ctx, i_decode, "decodeImage", 1));
    JS_SetPropertyStr(ctx, host, "imageSize", JS_NewCFunction(ctx, i_size, "imageSize", 1));
}

int mvmz_image_write_png(const char *path, uint8_t *rgba, int w, int h)
{
    for (size_t i = 3; i < (size_t)w * h * 4; i += 4)
        rgba[i] = 255;
    return stbi_write_png(path, w, h, 4, rgba, w * 4) ? 0 : -1;
}
