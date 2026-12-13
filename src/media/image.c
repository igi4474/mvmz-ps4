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

MJS_FN(i_decode)
{
    size_t len;
    uint8_t *data = argc ? mjs_get_array_buffer(ctx, &len, argv[0]) : NULL;
    if (!data) {
        mjs_free(ctx, mjs_get_exception(ctx));
        return MJS_NULL;
    }
    double t0 = mvmz_mono_ms();
    int w, h, comp;
    stbi_uc *px = stbi_load_from_memory(data, (int)len, &w, &h, &comp, 4);
    mvmz_image_stats.decode_ms += mvmz_mono_ms() - t0;
    if (!px) {
        mvmz_log("image: decode failed: %s", stbi_failure_reason());
        return MJS_NULL;
    }
    // straight alpha, as decoded: WebGL uploads copy it unchanged unless UNPACK_PREMULTIPLY_ALPHA
    // asks otherwise (exact for transparent texels); Canvas 2D makes a premultiplied copy the
    // first time it draws the image (c2d.c read_source)
    mvmz_image_stats.decoded++;
    mjs_val o = mjs_new_object(ctx);
    mjs_set_property_str(ctx, o, "width", mjs_new_int32(ctx, w));
    mjs_set_property_str(ctx, o, "height", mjs_new_int32(ctx, h));
    // stb_image allocates with malloc (STBI_MALLOC default)
    mjs_set_property_str(ctx, o, "rgba", mjs_new_array_buffer_malloced(ctx, px, (size_t)w * h * 4));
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
    mjs_ref fn;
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
    mjs_ctx *ctx = vctx;
    DecodeJob *j = data;
    free(j->bytes);
    if (cancelled) {
        free(j->px);
    } else {
        mvmz_image_stats.decode_ms += j->ms;
        mjs_val o = MJS_NULL;
        if (j->px) {
            mvmz_image_stats.decoded++;
            o = mjs_new_object(ctx);
            mjs_set_property_str(ctx, o, "width", mjs_new_int32(ctx, j->w));
            mjs_set_property_str(ctx, o, "height", mjs_new_int32(ctx, j->h));
            mjs_set_property_str(ctx, o, "rgba", mjs_new_array_buffer_malloced(ctx, j->px, (size_t)j->w * j->h * 4));
        } else
            mvmz_log("image: decode failed: %s", j->why);
        mjs_val r = mjs_call(ctx, j->fn, MJS_UNDEFINED, 1, &o);
        if (mjs_is_exception(r))
            mvmz_loop_report_exception(ctx);
        mjs_free(ctx, r);
        mjs_free(ctx, o);
        mvmz_loop_microtasks(ctx);
    }
    mjs_ref_clear(ctx, &j->fn);
    free(j);
}

static void decode_nothing(void *data)
{
    (void)data;
}

MJS_FN(i_decode_async)
{
    if (argc < 2 || !mjs_is_function(ctx, argv[1]))
        return mjs_throw_type_error(ctx, "decodeImageAsync: no callback");
    size_t len = 0;
    uint8_t *data = mjs_get_array_buffer(ctx, &len, argv[0]);
    if (!data)
        mjs_free(ctx, mjs_get_exception(ctx));
    DecodeJob *j = calloc(1, sizeof *j);
    if (!j)
        return mjs_throw_out_of_memory(ctx);
    snprintf(j->why, sizeof j->why, "no data");
    if (data && len) {
        // a copy: the worker must not read a buffer the JS thread may free meanwhile
        if (!(j->bytes = malloc(len))) {
            free(j);
            return mjs_throw_out_of_memory(ctx);
        }
        memcpy(j->bytes, data, len);
        j->len = len;
    }
    mjs_ref_init(&j->fn);
    mjs_ref_set(ctx, MJS_UNDEFINED, &j->fn, argv[1]);
    mvmz_workers_submit(j->bytes ? decode_run : decode_nothing, decode_done, j);
    return MJS_UNDEFINED;
}

MJS_FN(i_size)
{
    size_t len;
    uint8_t *data = argc ? mjs_get_array_buffer(ctx, &len, argv[0]) : NULL;
    if (!data) {
        mjs_free(ctx, mjs_get_exception(ctx));
        return MJS_NULL;
    }
    int w, h, comp;
    if (!stbi_info_from_memory(data, (int)len, &w, &h, &comp))
        return MJS_NULL;
    mjs_val a = mjs_new_array(ctx);
    mjs_set_property_uint32(ctx, a, 0, mjs_new_int32(ctx, w));
    mjs_set_property_uint32(ctx, a, 1, mjs_new_int32(ctx, h));
    return a;
}

void mvmz_image_install(mjs_ctx *ctx, mjs_val host)
{
    mjs_set_property_str(ctx, host, "decodeImage", mjs_new_function(ctx, i_decode, "decodeImage", 1));
    mjs_set_property_str(ctx, host, "decodeImageAsync", mjs_new_function(ctx, i_decode_async, "decodeImageAsync", 2));
    mjs_set_property_str(ctx, host, "imageSize", mjs_new_function(ctx, i_size, "imageSize", 1));
}

int mvmz_image_write_png(const char *path, uint8_t *rgba, int w, int h)
{
    for (size_t i = 3; i < (size_t)w * h * 4; i += 4)
        rgba[i] = 255;
    return stbi_write_png(path, w, h, 4, rgba, w * 4) ? 0 : -1;
}
