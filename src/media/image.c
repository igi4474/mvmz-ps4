#include "media/image.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host/clock.h"
#include "host/log.h"
#include "host/workers.h"
#include "js/loop.h"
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
    // straight alpha, as decoded: WebGL uploads copy it unchanged unless UNPACK_PREMULTIPLY_ALPHA
    // asks otherwise (exact for transparent texels); Canvas 2D makes a premultiplied copy the
    // first time it draws the image (c2d.c read_source)
    mvmz_image_stats.decoded++;
    JSValue o = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, o, "width", JS_NewInt32(ctx, w));
    JS_SetPropertyStr(ctx, o, "height", JS_NewInt32(ctx, h));
    JS_SetPropertyStr(ctx, o, "rgba", JS_NewArrayBuffer(ctx, px, (size_t)w * h * 4, 0, realloc_stb, NULL, 0));
    return o;
}

// ---- decodes on the worker pool: decodeImageAsync(ArrayBuffer, fn(img or null))
typedef struct {
    uint8_t *bytes;
    size_t len;
    stbi_uc *px;
    int w, h;
    double ms;
    char why[96];
    JSValue fn;
} DecodeJob;

static void decode_run(void *data)
{
    DecodeJob *j = data;
    double t0 = mvmz_mono_ms();
    int comp;
    j->px = stbi_load_from_memory(j->bytes, (int)j->len, &j->w, &j->h, &comp, 4);
    j->ms = mvmz_mono_ms() - t0;
    if (!j->px) {
        const char *r = stbi_failure_reason();   // thread-local in stb_image
        snprintf(j->why, sizeof j->why, "%s", r ? r : "?");
    }
    free(j->bytes);
    j->bytes = NULL;
}

static void decode_done(void *vctx, void *data, int cancelled)
{
    JSContext *ctx = vctx;
    DecodeJob *j = data;
    free(j->bytes);
    if (cancelled) {
        free(j->px);
    } else {
        mvmz_image_stats.decode_ms += j->ms;
        JSValue o = JS_NULL;
        if (j->px) {
            mvmz_image_stats.decoded++;
            o = JS_NewObject(ctx);
            JS_SetPropertyStr(ctx, o, "width", JS_NewInt32(ctx, j->w));
            JS_SetPropertyStr(ctx, o, "height", JS_NewInt32(ctx, j->h));
            JS_SetPropertyStr(ctx, o, "rgba", JS_NewArrayBuffer(ctx, j->px, (size_t)j->w * j->h * 4, 0, realloc_stb, NULL, 0));
        } else
            mvmz_log("image: decode failed: %s", j->why);
        JSValue r = JS_Call(ctx, j->fn, JS_UNDEFINED, 1, &o);
        if (JS_IsException(r))
            mvmz_loop_report_exception(ctx);
        JS_FreeValue(ctx, r);
        JS_FreeValue(ctx, o);
        mvmz_loop_microtasks(ctx);
    }
    JS_FreeValue(ctx, j->fn);
    free(j);
}

static void decode_nothing(void *data)
{
    (void)data;
}

static JSValue i_decode_async(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    if (argc < 2 || !JS_IsFunction(ctx, argv[1]))
        return JS_ThrowTypeError(ctx, "decodeImageAsync: no callback");
    size_t len = 0;
    uint8_t *data = JS_GetArrayBuffer(ctx, &len, argv[0]);
    if (!data)
        JS_FreeValue(ctx, JS_GetException(ctx));
    DecodeJob *j = calloc(1, sizeof *j);
    if (!j)
        return JS_ThrowOutOfMemory(ctx);
    snprintf(j->why, sizeof j->why, "no data");
    if (data && len) {
        // a copy: the worker must not read a buffer the JS thread may free meanwhile
        if (!(j->bytes = malloc(len))) {
            free(j);
            return JS_ThrowOutOfMemory(ctx);
        }
        memcpy(j->bytes, data, len);
        j->len = len;
    }
    j->fn = JS_DupValue(ctx, argv[1]);
    mvmz_workers_submit(j->bytes ? decode_run : decode_nothing, decode_done, j);
    return JS_UNDEFINED;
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
    JS_SetPropertyStr(ctx, host, "decodeImageAsync", JS_NewCFunction(ctx, i_decode_async, "decodeImageAsync", 2));
    JS_SetPropertyStr(ctx, host, "imageSize", JS_NewCFunction(ctx, i_size, "imageSize", 1));
}

int mvmz_image_write_png(const char *path, uint8_t *rgba, int w, int h)
{
    for (size_t i = 3; i < (size_t)w * h * 4; i += 4)
        rgba[i] = 255;
    return stbi_write_png(path, w, h, 4, rgba, w * 4) ? 0 : -1;
}
