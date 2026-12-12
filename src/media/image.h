#pragma once
#include "quickjs.h"

// decodeImage(ArrayBuffer) -> {width, height, rgba: ArrayBuffer (straight alpha)} or null.
// decodeImageAsync(ArrayBuffer, fn): the same on the worker pool; fn(img or null) runs on the JS
// thread when the pool is drained (once per frame; in submission order under the virtual clock).
// imageSize(ArrayBuffer) -> [width, height] from the PNG/JPEG header, or null.
void mvmz_image_install(JSContext *ctx, JSValue host);

typedef struct {
    int decoded;
    double decode_ms;
} MvmzImageStats;
extern MvmzImageStats mvmz_image_stats;

// Writes top-down RGBA as PNG (opaque: alpha forced to 255). Returns 0 on success.
int mvmz_image_write_png(const char *path, uint8_t *rgba, int w, int h);
