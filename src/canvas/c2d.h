#pragma once
// Canvas 2D drawing on pixman (DESIGN 5.3). The context object and its state live in JS
// (src/dom/canvas2d.js); this file owns the pixels and draws. Each canvas has a surface: its
// pixels are an ArrayBuffer of premultiplied RGBA (what WebGL uploads through __rgba/__premul),
// and a Float64Array of drawing state (layout S_* below, shared with canvas2d.js) that JS keeps
// current, so draw calls pass only their own arguments.
//
// host.c2d functions:
//   surface(ArrayBuffer, w, h, Float64Array state) -> surface
//   fillRect(s, x, y, w, h, style) / clearRect(s, x, y, w, h)
//   fillPath(s, Float64Array xy (device px), Int32Array counts, evenodd, style, stroke)
//   drawImage(s, source, sx, sy, sw, sh, dx, dy, dw, dh)    source: surface, or {__rgba,__w,__h,__premul}
//   text(s, string, x, y, maxWidth (< 0: none), stroke, style)
//   measure(fontId, string) -> [width, left, right, ascent, descent, fontAscent, fontDescent]
//   font(families, px, weight, italic) -> fontId;  addFont(family, ArrayBuffer, weight, italic) -> face or -1
//   hasFont(family) -> bool
//   getImageData(s, x, y, w, h) -> ArrayBuffer (straight alpha);  putImageData(s, Uint8ClampedArray, iw, ih,
//     dx, dy, dirtyX, dirtyY, dirtyW, dirtyH)
//   encodePNG(s) -> ArrayBuffer
// style: null = the colour in the state (S_FILL or S_STROKE), else a CanvasGradient/CanvasPattern
// (fields _k kind 1 linear 2 radial 3 pattern, _c coordinates, _s stops [offset, rgba, ...],
// _img/_rep for patterns).
#include "js/mvmz_js.h"

enum {
    S_A, S_B, S_C, S_D, S_E, S_F,   // transform
    S_ALPHA,                        // globalAlpha
    S_OP,                           // composite operation (index into canvas2d.js OPS)
    S_SMOOTH,                       // imageSmoothingEnabled
    S_FILL, S_STROKE,               // colours: r << 24 | g << 16 | b << 8 | a (straight alpha)
    S_LINEW, S_JOIN,                // lineWidth, lineJoin (0 miter, 1 round, 2 bevel)
    S_CLIP, S_CX0, S_CY0, S_CX1, S_CY1,   // rectangular clip in device pixels (S_CLIP = 1 if set)
    S_ALIGN,                        // 0 left, 1 center, 2 right (start/end resolved by JS)
    S_BASE,                         // 0 alphabetic, 1 top, 2 hanging, 3 middle, 4 ideographic, 5 bottom
    S_FONT,                         // font instance id
    S_COUNT
};

#ifdef MVMZ_JS_JSC   // the JSC copy links next to the QuickJS one (JSC trial)
#define mvmz_c2d_install mvmz_c2d_jsc_install
#define mvmz_c2d_stats mvmz_c2d_jsc_stats
#endif
void mvmz_c2d_install(mjs_ctx *ctx, mjs_val host);

typedef struct {
    int surfaces;
    double draw_ms;     // time inside drawing calls
    double text_ms;
    int text_calls;
} MvmzC2dStats;
extern MvmzC2dStats mvmz_c2d_stats;
