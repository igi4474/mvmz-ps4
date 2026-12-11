#pragma once
#include "quickjs.h"

// decodeImage(ArrayBuffer) -> {width, height, rgba: ArrayBuffer (premultiplied alpha)} or null.
// imageSize(ArrayBuffer) -> [width, height] from the PNG/JPEG header, or null.
// Synchronous for now; the decode moves to a worker thread in the performance phase.
void mvmz_image_install(JSContext *ctx, JSValue host);

typedef struct {
    int decoded;
    double decode_ms;
} MvmzImageStats;
extern MvmzImageStats mvmz_image_stats;

// Writes top-down RGBA as PNG (opaque: alpha forced to 255). Returns 0 on success.
int mvmz_image_write_png(const char *path, uint8_t *rgba, int w, int h);
