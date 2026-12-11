// Canvas 2D drawing on pixman. See c2d.h.
//
// Pixels are PIXMAN_a8b8g8r8 (bytes R, G, B, A), premultiplied, as Chrome keeps canvases.
// Anti-aliased shapes (paths, fractional or rotated rectangles, transformed images) go through a
// small scanline rasteriser with 16 sub-scanlines and exact horizontal coverage (close to Skia's analytic AA)
// supersampling. Composite operations map 1:1 to pixman; the ones the spec makes "unbounded"
// (source-in, source-out, destination-in, destination-atop, copy) also clear the clip area
// outside the drawn shape, as Chrome does.
#include "canvas/c2d.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "canvas/font.h"
#include "host/clock.h"
#include "host/log.h"
#include "pixman.h"

unsigned char *stbi_write_png_to_mem(const unsigned char *pixels, int stride_bytes, int x, int y, int n, int *out_len);

MvmzC2dStats mvmz_c2d_stats;

typedef struct {
    pixman_image_t *img;   // NULL for a 0-sized canvas
    uint8_t *px;
    int w, h;
    JSValue buf, state;    // ArrayBuffer of px, Float64Array of the state
    double *S;
} Surface;

typedef struct {
    int x0, y0, x1, y1;
} Box;

static JSClassID g_surf_class;
static int g_warned_rep;

static const pixman_op_t k_ops[] = {
    PIXMAN_OP_OVER, PIXMAN_OP_IN, PIXMAN_OP_OUT, PIXMAN_OP_ATOP, PIXMAN_OP_OVER_REVERSE, PIXMAN_OP_IN_REVERSE,
    PIXMAN_OP_OUT_REVERSE, PIXMAN_OP_ATOP_REVERSE, PIXMAN_OP_ADD, PIXMAN_OP_SRC, PIXMAN_OP_XOR, PIXMAN_OP_MULTIPLY,
    PIXMAN_OP_SCREEN, PIXMAN_OP_OVERLAY, PIXMAN_OP_DARKEN, PIXMAN_OP_LIGHTEN, PIXMAN_OP_COLOR_DODGE,
    PIXMAN_OP_COLOR_BURN, PIXMAN_OP_HARD_LIGHT, PIXMAN_OP_SOFT_LIGHT, PIXMAN_OP_DIFFERENCE, PIXMAN_OP_EXCLUSION,
    PIXMAN_OP_HSL_HUE, PIXMAN_OP_HSL_SATURATION, PIXMAN_OP_HSL_COLOR, PIXMAN_OP_HSL_LUMINOSITY};
#define N_OPS ((int)(sizeof k_ops / sizeof k_ops[0]))

static int op_unbounded(int op)
{
    return op == 1 || op == 2 || op == 5 || op == 7 || op == 9;
}

static uint8_t mul255(unsigned c, unsigned a)   // Skia's SkMulDiv255Round
{
    unsigned x = c * a + 128;
    return (uint8_t)((x + (x >> 8)) >> 8);
}

// ------------------------------------------------------------------ surfaces
static void surf_finalizer(JSRuntime *rt, JSValue val)
{
    Surface *s = JS_GetOpaque(val, g_surf_class);
    if (!s)
        return;
    if (s->img)
        pixman_image_unref(s->img);
    JS_FreeValueRT(rt, s->buf);
    JS_FreeValueRT(rt, s->state);
    free(s);
    mvmz_c2d_stats.surfaces--;
}

static void surf_mark(JSRuntime *rt, JSValueConst val, JS_MarkFunc *mark)
{
    Surface *s = JS_GetOpaque(val, g_surf_class);
    if (s) {
        JS_MarkValue(rt, s->buf, mark);
        JS_MarkValue(rt, s->state, mark);
    }
}

static JSClassDef k_surf_def = {"CanvasSurface", .finalizer = surf_finalizer, .gc_mark = surf_mark};

static Surface *surf_arg(JSContext *ctx, JSValueConst v)
{
    Surface *s = JS_GetOpaque(v, g_surf_class);
    if (!s)
        JS_ThrowTypeError(ctx, "not a canvas surface");
    return s;
}

static double num(JSContext *ctx, JSValueConst v)
{
    double d;
    if (JS_ToFloat64(ctx, &d, v))
        return NAN;
    return d;
}

static uint8_t *typed_bytes(JSContext *ctx, JSValueConst v, size_t *len)
{
    size_t n;
    uint8_t *ab = JS_GetArrayBuffer(ctx, &n, v);
    if (ab) {
        *len = n;
        return ab;
    }
    JS_FreeValue(ctx, JS_GetException(ctx));
    size_t off = 0, bpe = 0;
    JSValue buf = JS_GetTypedArrayBuffer(ctx, v, &off, &n, &bpe);
    if (JS_IsException(buf)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        return NULL;
    }
    size_t total;
    ab = JS_GetArrayBuffer(ctx, &total, buf);
    JS_FreeValue(ctx, buf);
    if (!ab)
        return NULL;
    *len = n;
    return ab + off;
}

static JSValue c_surface(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    size_t len, slen;
    uint8_t *px = typed_bytes(ctx, argv[0], &len);
    int w = (int)num(ctx, argv[1]), h = (int)num(ctx, argv[2]);
    uint8_t *st = typed_bytes(ctx, argv[3], &slen);
    if (!px || !st || slen < S_COUNT * sizeof(double) || w < 0 || h < 0 || len < (size_t)w * h * 4)
        return JS_ThrowTypeError(ctx, "c2d.surface: bad arguments");
    Surface *s = calloc(1, sizeof *s);
    if (!s)
        return JS_ThrowOutOfMemory(ctx);
    s->px = px;
    s->w = w;
    s->h = h;
    s->S = (double *)st;
    s->buf = JS_DupValue(ctx, argv[0]);
    s->state = JS_DupValue(ctx, argv[3]);
    if (w && h)
        s->img = pixman_image_create_bits(PIXMAN_a8b8g8r8, w, h, (uint32_t *)px, w * 4);
    JSValue o = JS_NewObjectClass(ctx, g_surf_class);
    JS_SetOpaque(o, s);
    mvmz_c2d_stats.surfaces++;
    return o;
}

// ------------------------------------------------------------------ helpers
static Box box_isect(Box a, Box b)
{
    Box r = {a.x0 > b.x0 ? a.x0 : b.x0, a.y0 > b.y0 ? a.y0 : b.y0, a.x1 < b.x1 ? a.x1 : b.x1, a.y1 < b.y1 ? a.y1 : b.y1};
    if (r.x1 < r.x0)
        r.x1 = r.x0;
    if (r.y1 < r.y0)
        r.y1 = r.y0;
    return r;
}

static int box_empty(Box b)
{
    return b.x1 <= b.x0 || b.y1 <= b.y0;
}

// Surface area the clip allows.
static Box clip_box(const Surface *s)
{
    Box b = {0, 0, s->w, s->h};
    if (s->S[S_CLIP] != 0) {
        Box c = {(int)s->S[S_CX0], (int)s->S[S_CY0], (int)s->S[S_CX1], (int)s->S[S_CY1]};
        b = box_isect(b, c);
    }
    return b;
}

static int near_int(double v)
{
    return fabs(v - floor(v + 0.5)) < 1e-4;
}

static int is_translate(const double *S)
{
    return S[S_A] == 1 && S[S_B] == 0 && S[S_C] == 0 && S[S_D] == 1;
}

static void xform(const double *S, double x, double y, double *ox, double *oy)
{
    *ox = S[S_A] * x + S[S_C] * y + S[S_E];
    *oy = S[S_B] * x + S[S_D] * y + S[S_F];
}

// Inverse of the state transform as a pixman_f_transform (device -> user). 0 if singular.
static int inverse_ctm(const double *S, struct pixman_f_transform *t)
{
    double a = S[S_A], b = S[S_B], c = S[S_C], d = S[S_D], e = S[S_E], f = S[S_F];
    double det = a * d - b * c;
    if (fabs(det) < 1e-12)
        return 0;
    memset(t, 0, sizeof *t);
    t->m[0][0] = d / det;
    t->m[0][1] = -c / det;
    t->m[0][2] = (c * f - d * e) / det;
    t->m[1][0] = -b / det;
    t->m[1][1] = a / det;
    t->m[1][2] = (b * e - a * f) / det;
    t->m[2][2] = 1;
    return 1;
}

static void set_transform(pixman_image_t *img, const struct pixman_f_transform *ft)
{
    pixman_transform_t t;
    pixman_transform_from_pixman_f_transform(&t, ft);
    pixman_image_set_transform(img, &t);
}

static pixman_image_t *solid(uint32_t rgba, double alpha)
{
    unsigned a = (unsigned)lround((rgba & 255) * (alpha < 0 ? 0 : alpha > 1 ? 1 : alpha));
    pixman_color_t c = {(uint16_t)(mul255(rgba >> 24, a) * 257), (uint16_t)(mul255((rgba >> 16) & 255, a) * 257),
                        (uint16_t)(mul255((rgba >> 8) & 255, a) * 257), (uint16_t)(a * 257)};
    return pixman_image_create_solid_fill(&c);
}

// ------------------------------------------------------------------ rasteriser
#define SS 16
typedef struct {
    double x0, y0, x1, y1, dxdy;
    int dir;
} Edge;
typedef struct {
    double x;
    int dir;
} Cross;

static int cross_cmp(const void *a, const void *b)
{
    double d = ((const Cross *)a)->x - ((const Cross *)b)->x;
    return d < 0 ? -1 : d > 0;
}

// Coverage mask of polygons (device coordinates; each contour closed implicitly) inside `lim`.
// Returns an a8 image placed at *out, or NULL if nothing is covered.
static pixman_image_t *raster(const double *xy, const int *counts, int ncont, int evenodd, Box lim, Box *out)
{
    int npts = 0;
    for (int i = 0; i < ncont; i++)
        npts += counts[i] > 0 ? counts[i] : 0;
    if (npts < 3)
        return NULL;
    Edge *e = malloc(sizeof *e * npts);
    Cross *cr = malloc(sizeof *cr * npts);
    if (!e || !cr) {
        free(e);
        free(cr);
        return NULL;
    }
    int ne = 0;
    double bx0 = 1e30, by0 = 1e30, bx1 = -1e30, by1 = -1e30;
    const double *p = xy;
    for (int c = 0; c < ncont; c++) {
        int n = counts[c];
        if (n <= 0)
            continue;
        for (int i = 0; i < n; i++) {
            double ax = p[2 * i], ay = p[2 * i + 1];
            double bx = p[2 * ((i + 1) % n)], by = p[2 * ((i + 1) % n) + 1];
            if (!isfinite(ax) || !isfinite(ay) || !isfinite(bx) || !isfinite(by))
                continue;
            if (ax < bx0) bx0 = ax;
            if (ax > bx1) bx1 = ax;
            if (ay < by0) by0 = ay;
            if (ay > by1) by1 = ay;
            if (ay == by)
                continue;
            Edge *ed = &e[ne++];
            if (ay < by) {
                ed->x0 = ax; ed->y0 = ay; ed->x1 = bx; ed->y1 = by; ed->dir = 1;
            } else {
                ed->x0 = bx; ed->y0 = by; ed->x1 = ax; ed->y1 = ay; ed->dir = -1;
            }
            ed->dxdy = (ed->x1 - ed->x0) / (ed->y1 - ed->y0);
        }
        p += 2 * n;
    }
    Box b = {(int)floor(bx0), (int)floor(by0), (int)ceil(bx1), (int)ceil(by1)};
    if (bx0 < -1e6 || by0 < -1e6) {   // clamp absurd coordinates before the int conversion matters
        if (bx0 < -1e6) b.x0 = lim.x0;
        if (by0 < -1e6) b.y0 = lim.y0;
    }
    if (bx1 > 1e6) b.x1 = lim.x1;
    if (by1 > 1e6) b.y1 = lim.y1;
    b = box_isect(b, lim);
    pixman_image_t *mask = NULL;
    if (ne && !box_empty(b)) {
        int W = b.x1 - b.x0, H = b.y1 - b.y0;
        mask = pixman_image_create_bits(PIXMAN_a8, W, H, NULL, 0);
        float *acc = malloc(sizeof *acc * (W + 1));
        if (mask && acc) {
            uint8_t *md = (uint8_t *)pixman_image_get_data(mask);
            int ms = pixman_image_get_stride(mask);
            for (int y = b.y0; y < b.y1; y++) {
                memset(acc, 0, sizeof *acc * (W + 1));
                int hit = 0;
                for (int s = 0; s < SS; s++) {
                    double sy = y + (s + 0.5) / SS;
                    int nc = 0;
                    for (int i = 0; i < ne; i++)
                        if (sy >= e[i].y0 && sy < e[i].y1) {
                            cr[nc].x = e[i].x0 + (sy - e[i].y0) * e[i].dxdy;
                            cr[nc].dir = e[i].dir;
                            nc++;
                        }
                    if (nc < 2)
                        continue;
                    qsort(cr, nc, sizeof *cr, cross_cmp);
                    int wind = 0;
                    double xa = 0;
                    for (int i = 0; i < nc; i++) {
                        int was = evenodd ? (wind & 1) : wind != 0;
                        wind += cr[i].dir;
                        int now = evenodd ? (wind & 1) : wind != 0;
                        if (!was && now) {
                            xa = cr[i].x;
                        } else if (was && !now) {
                            double l = xa - b.x0, r = cr[i].x - b.x0;
                            if (l < 0) l = 0;
                            if (r > W) r = W;
                            if (r <= l)
                                continue;
                            hit = 1;
                            int il = (int)l, ir = (int)r;
                            const float k = 1.0f / SS;
                            if (il == ir) {
                                acc[il] += (float)(r - l) * k;
                            } else {
                                acc[il] += (float)(il + 1 - l) * k;
                                for (int x = il + 1; x < ir; x++)
                                    acc[x] += k;
                                if (ir < W)
                                    acc[ir] += (float)(r - ir) * k;
                            }
                        }
                    }
                }
                if (!hit)
                    continue;
                uint8_t *row = md + (size_t)(y - b.y0) * ms;
                for (int x = 0; x < W; x++) {
                    float v = acc[x] * 255.0f + 0.5f;
                    row[x] = v >= 255.0f ? 255 : (uint8_t)v;
                }
            }
        } else if (mask) {
            pixman_image_unref(mask);
            mask = NULL;
        }
        free(acc);
    }
    free(e);
    free(cr);
    *out = b;
    return mask;
}

// ------------------------------------------------------------------ styles
static void read_coords(JSContext *ctx, JSValueConst o, double *c, int n)
{
    JSValue a = JS_GetPropertyStr(ctx, o, "_c");
    for (int i = 0; i < n; i++) {
        JSValue v = JS_GetPropertyUint32(ctx, a, i);
        c[i] = num(ctx, v);
        JS_FreeValue(ctx, v);
    }
    JS_FreeValue(ctx, a);
}

static int read_source(JSContext *ctx, JSValueConst src, pixman_image_t **img, uint8_t **copy, int *w, int *h);

// Source image for a fill/stroke. *alpha_left: global alpha the caller still applies (1 if baked in).
// *nothing = 1 if the style paints nothing (degenerate gradient).
static pixman_image_t *style_source(JSContext *ctx, Surface *s, JSValueConst style, int stroke, double *alpha_left,
                                    int *nothing, uint8_t **owned)
{
    double ga = s->S[S_ALPHA];
    *alpha_left = 1;
    *nothing = 0;
    *owned = NULL;
    if (!JS_IsObject(style))
        return solid((uint32_t)s->S[stroke ? S_STROKE : S_FILL], ga);
    JSValue kv = JS_GetPropertyStr(ctx, style, "_k");
    int kind = (int)num(ctx, kv);
    JS_FreeValue(ctx, kv);
    pixman_image_t *img = NULL;
    if (kind == 1 || kind == 2) {
        double c[6];
        read_coords(ctx, style, c, kind == 1 ? 4 : 6);
        JSValue sa = JS_GetPropertyStr(ctx, style, "_s");
        int64_t n2 = 0;
        JS_GetLength(ctx, sa, &n2);
        int n = (int)(n2 / 2);
        if (n == 0) {   // no stops: transparent black
            JS_FreeValue(ctx, sa);
            *nothing = 1;
            return NULL;
        }
        pixman_gradient_stop_t *st = calloc(n, sizeof *st);
        for (int i = 0; st && i < n; i++) {
            JSValue ov = JS_GetPropertyUint32(ctx, sa, 2 * i), cv = JS_GetPropertyUint32(ctx, sa, 2 * i + 1);
            double off = num(ctx, ov);
            uint32_t col = (uint32_t)num(ctx, cv);
            JS_FreeValue(ctx, ov);
            JS_FreeValue(ctx, cv);
            st[i].x = pixman_double_to_fixed(off);
            st[i].color.red = (uint16_t)((col >> 24) * 257);
            st[i].color.green = (uint16_t)(((col >> 16) & 255) * 257);
            st[i].color.blue = (uint16_t)(((col >> 8) & 255) * 257);
            st[i].color.alpha = (uint16_t)((col & 255) * 257);
        }
        JS_FreeValue(ctx, sa);
        if (!st)
            return NULL;
        if (kind == 1) {
            if (c[0] == c[2] && c[1] == c[3]) {
                free(st);
                *nothing = 1;
                return NULL;
            }
            pixman_point_fixed_t p1 = {pixman_double_to_fixed(c[0]), pixman_double_to_fixed(c[1])};
            pixman_point_fixed_t p2 = {pixman_double_to_fixed(c[2]), pixman_double_to_fixed(c[3])};
            img = pixman_image_create_linear_gradient(&p1, &p2, st, n);
        } else {
            if (c[0] == c[3] && c[1] == c[4] && c[2] == c[5]) {
                free(st);
                *nothing = 1;
                return NULL;
            }
            pixman_point_fixed_t p1 = {pixman_double_to_fixed(c[0]), pixman_double_to_fixed(c[1])};
            pixman_point_fixed_t p2 = {pixman_double_to_fixed(c[3]), pixman_double_to_fixed(c[4])};
            img = pixman_image_create_radial_gradient(&p1, &p2, pixman_double_to_fixed(c[2]), pixman_double_to_fixed(c[5]),
                                                      st, n);
        }
        free(st);
        if (img)
            pixman_image_set_repeat(img, PIXMAN_REPEAT_PAD);
    } else if (kind == 3) {
        JSValue iv = JS_GetPropertyStr(ctx, style, "_img"), rv = JS_GetPropertyStr(ctx, style, "_rep");
        int w, h, rep = (int)num(ctx, rv);
        JS_FreeValue(ctx, rv);
        if (read_source(ctx, iv, &img, owned, &w, &h) || !img) {
            JS_FreeValue(ctx, iv);
            *nothing = 1;
            return NULL;
        }
        JS_FreeValue(ctx, iv);
        if (rep != 3) {
            pixman_image_set_repeat(img, PIXMAN_REPEAT_NORMAL);
            if (rep != 0)
                if (!g_warned_rep) {
                    g_warned_rep = 1;
                    mvmz_log("canvas: repeat-x/repeat-y patterns are drawn as repeat");
                }
        }
        pixman_image_set_filter(img, s->S[S_SMOOTH] != 0 ? PIXMAN_FILTER_BILINEAR : PIXMAN_FILTER_NEAREST, NULL, 0);
    } else {
        return solid((uint32_t)s->S[stroke ? S_STROKE : S_FILL], ga);
    }
    if (!img)
        return NULL;
    struct pixman_f_transform ft;
    if (inverse_ctm(s->S, &ft))
        set_transform(img, &ft);
    *alpha_left = ga;
    return img;
}

// ------------------------------------------------------------------ compositing
static void scale_mask(pixman_image_t *mask, double alpha)
{
    unsigned a = (unsigned)lround(alpha * 255);
    uint8_t *d = (uint8_t *)pixman_image_get_data(mask);
    int st = pixman_image_get_stride(mask), w = pixman_image_get_width(mask), h = pixman_image_get_height(mask);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            d[(size_t)y * st + x] = mul255(d[(size_t)y * st + x], a);
}

// Composites src (through mask, a8 placed at mask_box.x0/y0, may be scaled here) over box b
// with the state's operation, global alpha `alpha` and clip. src coordinates = device
// coordinates + (sdx, sdy).
static void paint(Surface *s, pixman_image_t *src, int sdx, int sdy, pixman_image_t *mask, Box mask_box, Box b,
                  double alpha, int op_override)
{
    int op = op_override >= 0 ? op_override : (int)s->S[S_OP];
    if (op < 0 || op >= N_OPS)
        op = 0;
    Box cb = clip_box(s);
    Box db = box_isect(b, cb);
    pixman_image_t *amask = NULL;
    if (alpha < 1) {
        if (mask) {
            scale_mask(mask, alpha < 0 ? 0 : alpha);
        } else {
            pixman_color_t c = {0, 0, 0, (uint16_t)lround((alpha < 0 ? 0 : alpha) * 65535)};
            amask = pixman_image_create_solid_fill(&c);
        }
    }
    if (!box_empty(db)) {
        if (mask)
            pixman_image_composite32(k_ops[op], src, mask, s->img, db.x0 + sdx, db.y0 + sdy, db.x0 - mask_box.x0,
                                     db.y0 - mask_box.y0, db.x0, db.y0, db.x1 - db.x0, db.y1 - db.y0);
        else
            pixman_image_composite32(k_ops[op], src, amask, s->img, db.x0 + sdx, db.y0 + sdy, 0, 0, db.x0, db.y0,
                                     db.x1 - db.x0, db.y1 - db.y0);
    }
    if (op_override < 0 && op_unbounded(op)) {   // clear the rest of the clip area
        pixman_region32_t all, drawn;
        pixman_region32_init_rect(&all, cb.x0, cb.y0, cb.x1 - cb.x0, cb.y1 - cb.y0);
        pixman_region32_init_rect(&drawn, db.x0, db.y0, db.x1 - db.x0, db.y1 - db.y0);
        pixman_region32_subtract(&all, &all, &drawn);
        int n;
        pixman_box32_t *bx = pixman_region32_rectangles(&all, &n);
        pixman_color_t clear = {0, 0, 0, 0};
        if (n)
            pixman_image_fill_boxes(PIXMAN_OP_SRC, s->img, &clear, n, bx);
        pixman_region32_fini(&all);
        pixman_region32_fini(&drawn);
    }
    if (amask)
        pixman_image_unref(amask);
}

// Fills polygons (device coordinates) with a style.
static void fill_polys(JSContext *ctx, Surface *s, const double *xy, const int *counts, int ncont, int evenodd,
                       JSValueConst style, int stroke)
{
    double al;
    int nothing;
    uint8_t *owned;
    pixman_image_t *src = style_source(ctx, s, style, stroke, &al, &nothing, &owned);
    if (src) {
        Box lim = clip_box(s), mb;
        pixman_image_t *mask = raster(xy, counts, ncont, evenodd, lim, &mb);
        if (mask) {
            paint(s, src, 0, 0, mask, mb, mb, al, -1);
            pixman_image_unref(mask);
        } else if (op_unbounded((int)s->S[S_OP])) {
            Box none = {0, 0, 0, 0};
            paint(s, src, 0, 0, NULL, none, none, al, -1);
        }
        pixman_image_unref(src);
    } else if (nothing && op_unbounded((int)s->S[S_OP])) {
        pixman_color_t c = {0, 0, 0, 0};
        pixman_image_t *t = pixman_image_create_solid_fill(&c);
        Box lim = clip_box(s), mb;
        pixman_image_t *mask = raster(xy, counts, ncont, evenodd, lim, &mb);
        if (mask) {
            paint(s, t, 0, 0, mask, mb, mb, 1, -1);
            pixman_image_unref(mask);
        }
        pixman_image_unref(t);
    }
    free(owned);
}

// A rectangle in user space as a device quad; returns 1 and the integer box if it is an
// axis-aligned rectangle on whole pixels.
static int rect_quad(const double *S, double x, double y, double w, double h, double q[8], Box *b)
{
    xform(S, x, y, &q[0], &q[1]);
    xform(S, x + w, y, &q[2], &q[3]);
    xform(S, x + w, y + h, &q[4], &q[5]);
    xform(S, x, y + h, &q[6], &q[7]);
    if (S[S_B] != 0 || S[S_C] != 0)
        return 0;
    double x0 = fmin(q[0], q[4]), x1 = fmax(q[0], q[4]), y0 = fmin(q[1], q[5]), y1 = fmax(q[1], q[5]);
    if (!near_int(x0) || !near_int(x1) || !near_int(y0) || !near_int(y1))
        return 0;
    double lim = 1e7;
    b->x0 = (int)floor(fmax(x0, -lim) + 0.5);
    b->x1 = (int)floor(fmin(x1, lim) + 0.5);
    b->y0 = (int)floor(fmax(y0, -lim) + 0.5);
    b->y1 = (int)floor(fmin(y1, lim) + 0.5);
    return 1;
}

static JSValue c_fill_rect(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    Surface *s = surf_arg(ctx, argv[0]);
    if (!s)
        return JS_EXCEPTION;
    double x = num(ctx, argv[1]), y = num(ctx, argv[2]), w = num(ctx, argv[3]), h = num(ctx, argv[4]);
    if (!s->img || !isfinite(x) || !isfinite(y) || !isfinite(w) || !isfinite(h) || w == 0 || h == 0)
        return JS_UNDEFINED;
    double t0 = mvmz_mono_ms();
    double q[8];
    Box b;
    if (rect_quad(s->S, x, y, w, h, q, &b)) {
        double al;
        int nothing;
        uint8_t *owned;
        pixman_image_t *src = style_source(ctx, s, argv[5], 0, &al, &nothing, &owned);
        if (src) {
            Box none = {0, 0, 0, 0};
            paint(s, src, 0, 0, NULL, none, box_isect(b, (Box){0, 0, s->w, s->h}), al, -1);
            pixman_image_unref(src);
        }
        free(owned);
    } else {
        int n = 4;
        fill_polys(ctx, s, q, &n, 1, 0, argv[5], 0);
    }
    mvmz_c2d_stats.draw_ms += mvmz_mono_ms() - t0;
    return JS_UNDEFINED;
}

static JSValue c_clear_rect(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    Surface *s = surf_arg(ctx, argv[0]);
    if (!s)
        return JS_EXCEPTION;
    double x = num(ctx, argv[1]), y = num(ctx, argv[2]), w = num(ctx, argv[3]), h = num(ctx, argv[4]);
    if (!s->img || !isfinite(x) || !isfinite(y) || !isfinite(w) || !isfinite(h) || w == 0 || h == 0)
        return JS_UNDEFINED;
    double q[8];
    Box b;
    pixman_color_t black = {0, 0, 0, 0xffff};
    pixman_image_t *src = pixman_image_create_solid_fill(&black);
    if (rect_quad(s->S, x, y, w, h, q, &b)) {
        b = box_isect(b, clip_box(s));
        if (!box_empty(b)) {
            pixman_color_t clear = {0, 0, 0, 0};
            pixman_box32_t bx = {b.x0, b.y0, b.x1, b.y1};
            pixman_image_fill_boxes(PIXMAN_OP_SRC, s->img, &clear, 1, &bx);
        }
    } else {
        int n = 4;
        Box mb;
        pixman_image_t *mask = raster(q, &n, 1, 0, clip_box(s), &mb);
        if (mask) {
            paint(s, src, 0, 0, mask, mb, mb, 1, 6 /* destination-out */);
            pixman_image_unref(mask);
        }
    }
    pixman_image_unref(src);
    return JS_UNDEFINED;
}

static JSValue c_fill_path(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    Surface *s = surf_arg(ctx, argv[0]);
    if (!s)
        return JS_EXCEPTION;
    if (!s->img)
        return JS_UNDEFINED;
    size_t nxy, ncb;
    double *xy = (double *)typed_bytes(ctx, argv[1], &nxy);
    int *counts = (int *)typed_bytes(ctx, argv[2], &ncb);
    if (!xy || !counts)
        return JS_ThrowTypeError(ctx, "c2d.fillPath: bad arguments");
    int nc = (int)(ncb / sizeof(int));
    long total = 0;
    for (int i = 0; i < nc; i++)
        total += counts[i] > 0 ? counts[i] : 0;
    if ((size_t)total * 2 * sizeof(double) > nxy)
        return JS_ThrowRangeError(ctx, "c2d.fillPath: counts exceed the points");
    double t0 = mvmz_mono_ms();
    fill_polys(ctx, s, xy, counts, nc, JS_ToBool(ctx, argv[3]) > 0, argv[4], JS_ToBool(ctx, argv[5]) > 0);
    mvmz_c2d_stats.draw_ms += mvmz_mono_ms() - t0;
    return JS_UNDEFINED;
}

// ------------------------------------------------------------------ images
// Source pixels as a premultiplied pixman image (zero-copy for surfaces and premultiplied
// buffers). *copy is set if a converted copy had to be made (caller frees after unref).
static int read_source(JSContext *ctx, JSValueConst src, pixman_image_t **img, uint8_t **copy, int *w, int *h)
{
    *img = NULL;
    *copy = NULL;
    *w = *h = 0;
    Surface *ss = JS_GetOpaque(src, g_surf_class);
    if (ss) {
        if (!ss->img)
            return 0;
        *w = ss->w;
        *h = ss->h;
        *img = pixman_image_create_bits(PIXMAN_a8b8g8r8, ss->w, ss->h, (uint32_t *)ss->px, ss->w * 4);
        return 0;
    }
    if (!JS_IsObject(src))
        return -1;
    JSValue rgba = JS_GetPropertyStr(ctx, src, "__rgba");
    if (!JS_IsObject(rgba)) {
        JS_FreeValue(ctx, rgba);
        return 0;   // no pixels (yet): draws nothing
    }
    JSValue wv = JS_GetPropertyStr(ctx, src, "__w"), hv = JS_GetPropertyStr(ctx, src, "__h");
    JSValue pv = JS_GetPropertyStr(ctx, src, "__premul");
    int sw = (int)num(ctx, wv), sh = (int)num(ctx, hv), premul = JS_ToBool(ctx, pv) > 0;
    JS_FreeValue(ctx, wv);
    JS_FreeValue(ctx, hv);
    JS_FreeValue(ctx, pv);
    size_t len;
    uint8_t *px = typed_bytes(ctx, rgba, &len);
    JS_FreeValue(ctx, rgba);   // the source object keeps the buffer alive for this call
    if (!px || sw <= 0 || sh <= 0 || len < (size_t)sw * sh * 4)
        return 0;
    if (!premul) {
        // Straight pixels (decoded images, kept so for WebGL): a premultiplied copy, made on the
        // first draw and kept on the source as __pm (with __pmOf, the buffer it was made from, so
        // a new src is not drawn from a stale copy).
        JSValue pm = JS_GetPropertyStr(ctx, src, "__pm"), of = JS_GetPropertyStr(ctx, src, "__pmOf");
        rgba = JS_GetPropertyStr(ctx, src, "__rgba");
        size_t plen = 0;
        uint8_t *pp = JS_IsObject(pm) && JS_IsObject(of) && JS_VALUE_GET_PTR(of) == JS_VALUE_GET_PTR(rgba) ? typed_bytes(ctx, pm, &plen) : NULL;
        if (!pp || plen < (size_t)sw * sh * 4) {
            JS_FreeValue(ctx, pm);
            pm = JS_NewArrayBufferCopy(ctx, px, (size_t)sw * sh * 4);
            pp = JS_IsException(pm) ? NULL : typed_bytes(ctx, pm, &plen);
            if (!pp) {
                JS_FreeValue(ctx, pm);
                JS_FreeValue(ctx, of);
                JS_FreeValue(ctx, rgba);
                return -1;
            }
            for (size_t i = 0; i < (size_t)sw * sh * 4; i += 4) {
                unsigned a = pp[i + 3];
                if (a != 255) {
                    pp[i] = mul255(pp[i], a);
                    pp[i + 1] = mul255(pp[i + 1], a);
                    pp[i + 2] = mul255(pp[i + 2], a);
                }
            }
            JS_SetPropertyStr(ctx, src, "__pm", JS_DupValue(ctx, pm));
            JS_SetPropertyStr(ctx, src, "__pmOf", JS_DupValue(ctx, rgba));
        }
        JS_FreeValue(ctx, pm);   // the source object keeps it alive for this call
        JS_FreeValue(ctx, of);
        JS_FreeValue(ctx, rgba);
        px = pp;
    }
    *w = sw;
    *h = sh;
    *img = pixman_image_create_bits(PIXMAN_a8b8g8r8, sw, sh, (uint32_t *)px, sw * 4);
    return 0;
}

static JSValue c_draw_image(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    Surface *s = surf_arg(ctx, argv[0]);
    if (!s)
        return JS_EXCEPTION;
    if (!s->img)
        return JS_UNDEFINED;
    double sx = num(ctx, argv[2]), sy = num(ctx, argv[3]), sw = num(ctx, argv[4]), sh = num(ctx, argv[5]);
    double dx = num(ctx, argv[6]), dy = num(ctx, argv[7]), dw = num(ctx, argv[8]), dh = num(ctx, argv[9]);
    if (!isfinite(sx) || !isfinite(sy) || !isfinite(sw) || !isfinite(sh) || !isfinite(dx) || !isfinite(dy) ||
        !isfinite(dw) || !isfinite(dh))
        return JS_UNDEFINED;
    double t0 = mvmz_mono_ms();
    pixman_image_t *simg;
    uint8_t *copy;
    int iw, ih;
    if (read_source(ctx, argv[1], &simg, &copy, &iw, &ih)) {
        free(copy);
        return JS_UNDEFINED;
    }
    if (!simg) {
        free(copy);
        return JS_UNDEFINED;
    }
    // normalise negative sizes, then clip the source rectangle to the image (scaling the
    // destination with it)
    if (sw < 0) { sx += sw; sw = -sw; }
    if (sh < 0) { sy += sh; sh = -sh; }
    if (dw < 0) { dx += dw; dw = -dw; }
    if (dh < 0) { dy += dh; dh = -dh; }
    if (sw == 0 || sh == 0 || dw == 0 || dh == 0)
        goto done;
    double kx = dw / sw, ky = dh / sh;
    if (sx < 0) { dx -= sx * kx; dw += sx * kx; sw += sx; sx = 0; }
    if (sy < 0) { dy -= sy * ky; dh += sy * ky; sh += sy; sy = 0; }
    if (sx + sw > iw) { double cut = sx + sw - iw; sw -= cut; dw -= cut * kx; }
    if (sy + sh > ih) { double cut = sy + sh - ih; sh -= cut; dh -= cut * ky; }
    if (sw <= 0 || sh <= 0 || dw <= 0 || dh <= 0)
        goto done;
    // drawing a canvas onto itself: work from a copy
    uint32_t *sbits = pixman_image_get_data(simg);
    if ((uint8_t *)sbits == s->px) {
        uint8_t *c = malloc((size_t)iw * ih * 4);
        if (!c)
            goto done;
        memcpy(c, s->px, (size_t)iw * ih * 4);
        pixman_image_unref(simg);
        free(copy);
        copy = c;
        simg = pixman_image_create_bits(PIXMAN_a8b8g8r8, iw, ih, (uint32_t *)c, iw * 4);
        sbits = (uint32_t *)c;
    }
    const double *S = s->S;
    double alpha = S[S_ALPHA];
    if (is_translate(S) && sw == dw && sh == dh && near_int(sx) && near_int(sy) && near_int(sw) && near_int(sh) &&
        near_int(dx + S[S_E]) && near_int(dy + S[S_F])) {
        // plain copy
        int X = (int)floor(dx + S[S_E] + 0.5), Y = (int)floor(dy + S[S_F] + 0.5);
        int SX = (int)floor(sx + 0.5), SY = (int)floor(sy + 0.5);
        Box b = {X, Y, X + (int)floor(sw + 0.5), Y + (int)floor(sh + 0.5)}, none = {0, 0, 0, 0};
        paint(s, simg, SX - X, SY - Y, NULL, none, box_isect(b, (Box){0, 0, s->w, s->h}), alpha, -1);
    } else {
        // the source rectangle as its own image (edge pixels extend: no bleeding from outside it)
        int sxi = (int)floor(sx), syi = (int)floor(sy), sxe = (int)ceil(sx + sw), sye = (int)ceil(sy + sh);
        if (sxe > iw) sxe = iw;
        if (sye > ih) sye = ih;
        pixman_image_t *sub = pixman_image_create_bits(PIXMAN_a8b8g8r8, sxe - sxi, sye - syi,
                                                       sbits + (size_t)syi * iw + sxi, iw * 4);
        struct pixman_f_transform inv, map, tot;
        if (sub && inverse_ctm(S, &inv)) {
            // user -> sub-image: ((u - d) * s/d + s - sub origin)
            memset(&map, 0, sizeof map);
            map.m[0][0] = sw / dw;
            map.m[0][2] = sx - sxi - dx * sw / dw;
            map.m[1][1] = sh / dh;
            map.m[1][2] = sy - syi - dy * sh / dh;
            map.m[2][2] = 1;
            pixman_f_transform_multiply(&tot, &map, &inv);
            set_transform(sub, &tot);
            pixman_image_set_repeat(sub, PIXMAN_REPEAT_PAD);
            pixman_image_set_filter(sub, S[S_SMOOTH] != 0 ? PIXMAN_FILTER_BILINEAR : PIXMAN_FILTER_NEAREST, NULL, 0);
            double q[8];
            Box b;
            if (rect_quad(S, dx, dy, dw, dh, q, &b)) {
                Box none = {0, 0, 0, 0};
                paint(s, sub, 0, 0, NULL, none, box_isect(b, (Box){0, 0, s->w, s->h}), alpha, -1);
            } else {
                int n = 4;
                Box mb;
                pixman_image_t *mask = raster(q, &n, 1, 0, clip_box(s), &mb);
                if (mask) {
                    paint(s, sub, 0, 0, mask, mb, mb, alpha, -1);
                    pixman_image_unref(mask);
                }
            }
        }
        if (sub)
            pixman_image_unref(sub);
    }
done:
    pixman_image_unref(simg);
    free(copy);
    mvmz_c2d_stats.draw_ms += mvmz_mono_ms() - t0;
    return JS_UNDEFINED;
}

// ------------------------------------------------------------------ text
static int text_cps(JSContext *ctx, JSValueConst v, uint32_t **cps)
{
    size_t len;
    const char *str = JS_ToCStringLen(ctx, &len, v);
    if (!str) {
        *cps = NULL;
        return -1;
    }
    int n = mvmz_font_utf8_to_cps(str, len, cps);
    JS_FreeCString(ctx, str);
    return n;
}

static JSValue c_text(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    Surface *s = surf_arg(ctx, argv[0]);
    if (!s)
        return JS_EXCEPTION;
    if (!s->img)
        return JS_UNDEFINED;
    double x = num(ctx, argv[2]), y = num(ctx, argv[3]), maxw = num(ctx, argv[4]);
    int stroke = JS_ToBool(ctx, argv[5]) > 0;
    if (!isfinite(x) || !isfinite(y))
        return JS_UNDEFINED;
    double t0 = mvmz_mono_ms();
    uint32_t *cps;
    int n = text_cps(ctx, argv[1], &cps);
    if (n < 0)
        return JS_EXCEPTION;
    const double *S = s->S;
    int font = (int)S[S_FONT];
    MvmzTextMetrics m;
    mvmz_font_measure(font, cps, n, &m);
    double sx = 1;
    if (maxw >= 0 && m.width > maxw)
        sx = m.width > 0 ? maxw / m.width : 1;
    double w = m.width * sx;
    int align = (int)S[S_ALIGN];
    double ax = x - (align == 1 ? w / 2 : align == 2 ? w : 0);
    double ay = y;
    switch ((int)S[S_BASE]) {
    case 1: ay += m.em_ascent; break;                                  // top (em box, as Blink)
    case 2: ay += m.font_ascent * 0.8; break;                          // hanging
    case 3: ay += (m.em_ascent - m.em_descent) / 2; break;             // middle
    case 4: ay -= m.font_descent; break;                               // ideographic
    case 5: ay -= m.em_descent; break;                                 // bottom
    default: break;
    }
    double lw = S[S_LINEW];
    int ox, oy;
    pixman_image_t *mask = n ? mvmz_font_run_mask(font, cps, n, stroke ? (lw > 0 ? lw : 1) : 0, (int)S[S_JOIN], &ox, &oy)
                             : NULL;
    free(cps);
    if (mask) {
        double al;
        int nothing;
        uint8_t *owned;
        pixman_image_t *src = style_source(ctx, s, argv[6], stroke, &al, &nothing, &owned);
        int mw = pixman_image_get_width(mask), mh = pixman_image_get_height(mask);
        if (src && is_translate(S) && sx == 1) {
            int X = (int)floor(ax + S[S_E] + 0.5) - ox, Y = (int)floor(ay + S[S_F] + 0.5) - oy;
            Box mb = {X, Y, X + mw, Y + mh};
            paint(s, src, 0, 0, mask, mb, box_isect(mb, (Box){0, 0, s->w, s->h}), al, -1);
        } else if (src) {
            // general: the mask is resampled into a device-space mask through the transform
            struct pixman_f_transform inv, map, tot;
            if (inverse_ctm(S, &inv)) {
                memset(&map, 0, sizeof map);
                map.m[0][0] = 1 / sx;
                map.m[0][2] = ox - ax / sx;
                map.m[1][1] = 1;
                map.m[1][2] = oy - ay;
                map.m[2][2] = 1;
                pixman_f_transform_multiply(&tot, &map, &inv);
                double q[8];
                double ux0 = ax - ox * sx, uy0 = ay - oy;
                xform(S, ux0, uy0, &q[0], &q[1]);
                xform(S, ux0 + mw * sx, uy0, &q[2], &q[3]);
                xform(S, ux0 + mw * sx, uy0 + mh, &q[4], &q[5]);
                xform(S, ux0, uy0 + mh, &q[6], &q[7]);
                double bx0 = fmin(fmin(q[0], q[2]), fmin(q[4], q[6])), bx1 = fmax(fmax(q[0], q[2]), fmax(q[4], q[6]));
                double by0 = fmin(fmin(q[1], q[3]), fmin(q[5], q[7])), by1 = fmax(fmax(q[1], q[3]), fmax(q[5], q[7]));
                Box db = {(int)floor(bx0) - 1, (int)floor(by0) - 1, (int)ceil(bx1) + 1, (int)ceil(by1) + 1};
                db = box_isect(db, clip_box(s));
                if (!box_empty(db)) {
                    pixman_image_t *dm = pixman_image_create_bits(PIXMAN_a8, db.x1 - db.x0, db.y1 - db.y0, NULL, 0);
                    if (dm) {
                        set_transform(mask, &tot);
                        pixman_image_set_filter(mask, PIXMAN_FILTER_BILINEAR, NULL, 0);
                        pixman_image_composite32(PIXMAN_OP_SRC, mask, NULL, dm, db.x0, db.y0, 0, 0, 0, 0, db.x1 - db.x0,
                                                 db.y1 - db.y0);
                        paint(s, src, 0, 0, dm, db, db, al, -1);
                        pixman_image_unref(dm);
                    }
                }
            }
        }
        if (src)
            pixman_image_unref(src);
        free(owned);
        pixman_image_unref(mask);
    }
    mvmz_c2d_stats.text_calls++;
    mvmz_c2d_stats.text_ms += mvmz_mono_ms() - t0;
    return JS_UNDEFINED;
}

static JSValue c_measure(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    int font = (int)num(ctx, argv[0]);
    uint32_t *cps;
    int n = text_cps(ctx, argv[1], &cps);
    if (n < 0)
        return JS_EXCEPTION;
    MvmzTextMetrics m;
    mvmz_font_measure(font, cps, n, &m);
    free(cps);
    JSValue a = JS_NewArray(ctx);
    double v[9] = {m.width, m.left, m.right, m.ascent, m.descent, m.font_ascent, m.font_descent, m.em_ascent, m.em_descent};
    for (int i = 0; i < 9; i++)
        JS_SetPropertyUint32(ctx, a, i, JS_NewFloat64(ctx, v[i]));
    return a;
}

static JSValue c_font(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    const char *fam = JS_ToCString(ctx, argv[0]);
    if (!fam)
        return JS_EXCEPTION;
    int id = mvmz_font_resolve(fam, num(ctx, argv[1]), (int)num(ctx, argv[2]), JS_ToBool(ctx, argv[3]) > 0);
    JS_FreeCString(ctx, fam);
    return JS_NewInt32(ctx, id);
}

static JSValue c_add_font(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    const char *fam = JS_ToCString(ctx, argv[0]);
    if (!fam)
        return JS_EXCEPTION;
    size_t len;
    uint8_t *data = typed_bytes(ctx, argv[1], &len);
    int r = data ? mvmz_font_add(fam, data, len, (int)num(ctx, argv[2]), (int)num(ctx, argv[3])) : -1;
    JS_FreeCString(ctx, fam);
    return JS_NewInt32(ctx, r);
}

static JSValue c_has_font(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    const char *fam = JS_ToCString(ctx, argv[0]);
    if (!fam)
        return JS_EXCEPTION;
    int r = mvmz_font_has_family(fam);
    JS_FreeCString(ctx, fam);
    return JS_NewBool(ctx, r);
}

// ------------------------------------------------------------------ pixels
// ArrayBuffers allocated with js_malloc (counted by the GC), freed through the runtime
static void *ab_realloc(JSRuntime *rt, void *opaque, void *ptr, size_t size)
{
    if (!size) {
        js_free_rt(rt, ptr);
        return NULL;
    }
    return js_realloc_rt(rt, ptr, size);
}

static JSValue c_get_image_data(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    Surface *s = surf_arg(ctx, argv[0]);
    if (!s)
        return JS_EXCEPTION;
    int x = (int)floor(num(ctx, argv[1])), y = (int)floor(num(ctx, argv[2]));
    int w = (int)num(ctx, argv[3]), h = (int)num(ctx, argv[4]);
    if (w <= 0 || h <= 0 || (size_t)w * h > (1u << 28))
        return JS_ThrowRangeError(ctx, "getImageData: bad size");
    uint8_t *out = js_mallocz(ctx, (size_t)w * h * 4);
    if (!out)
        return JS_EXCEPTION;
    for (int j = 0; j < h; j++) {
        int sy = y + j;
        if (sy < 0 || sy >= s->h)
            continue;
        for (int i = 0; i < w; i++) {
            int sx = x + i;
            if (sx < 0 || sx >= s->w)
                continue;
            const uint8_t *p = s->px + ((size_t)sy * s->w + sx) * 4;
            uint8_t *o = out + ((size_t)j * w + i) * 4;
            unsigned a = p[3];
            if (a == 255) {
                memcpy(o, p, 4);
            } else if (a) {
                for (int k = 0; k < 3; k++) {
                    unsigned v = (p[k] * 255u + a / 2) / a;
                    o[k] = (uint8_t)(v > 255 ? 255 : v);
                }
                o[3] = (uint8_t)a;
            }
        }
    }
    return JS_NewArrayBuffer(ctx, out, (size_t)w * h * 4, 0, ab_realloc, NULL, 0);
}

static JSValue c_put_image_data(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    Surface *s = surf_arg(ctx, argv[0]);
    if (!s)
        return JS_EXCEPTION;
    size_t len;
    const uint8_t *d = typed_bytes(ctx, argv[1], &len);
    int iw = (int)num(ctx, argv[2]), ih = (int)num(ctx, argv[3]);
    int dx = (int)floor(num(ctx, argv[4])), dy = (int)floor(num(ctx, argv[5]));
    int rx = (int)floor(num(ctx, argv[6])), ry = (int)floor(num(ctx, argv[7]));
    int rw = (int)floor(num(ctx, argv[8])), rh = (int)floor(num(ctx, argv[9]));
    if (!d || iw <= 0 || ih <= 0 || len < (size_t)iw * ih * 4)
        return JS_UNDEFINED;
    // dirty rectangle: normalised and clipped to the image data
    if (rw < 0) { rx += rw; rw = -rw; }
    if (rh < 0) { ry += rh; rh = -rh; }
    if (rx < 0) { rw += rx; rx = 0; }
    if (ry < 0) { rh += ry; ry = 0; }
    if (rx + rw > iw) rw = iw - rx;
    if (ry + rh > ih) rh = ih - ry;
    for (int j = ry; j < ry + rh; j++) {
        int ty = dy + j;
        if (ty < 0 || ty >= s->h)
            continue;
        for (int i = rx; i < rx + rw; i++) {
            int tx = dx + i;
            if (tx < 0 || tx >= s->w)
                continue;
            const uint8_t *p = d + ((size_t)j * iw + i) * 4;
            uint8_t *o = s->px + ((size_t)ty * s->w + tx) * 4;
            unsigned a = p[3];
            o[0] = mul255(p[0], a);
            o[1] = mul255(p[1], a);
            o[2] = mul255(p[2], a);
            o[3] = (uint8_t)a;
        }
    }
    return JS_UNDEFINED;
}

static JSValue c_encode_png(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    Surface *s = surf_arg(ctx, argv[0]);
    if (!s)
        return JS_EXCEPTION;
    int w = s->w ? s->w : 1, h = s->h ? s->h : 1;
    uint8_t *straight = calloc((size_t)w * h, 4);
    if (!straight)
        return JS_ThrowOutOfMemory(ctx);
    for (size_t i = 0; s->img && i < (size_t)s->w * s->h * 4; i += 4) {
        unsigned a = s->px[i + 3];
        if (a == 255) {
            memcpy(straight + i, s->px + i, 4);
        } else if (a) {
            for (int k = 0; k < 3; k++) {
                unsigned v = (s->px[i + k] * 255u + a / 2) / a;
                straight[i + k] = (uint8_t)(v > 255 ? 255 : v);
            }
            straight[i + 3] = (uint8_t)a;
        }
    }
    int len = 0;
    unsigned char *png = stbi_write_png_to_mem(straight, w * 4, w, h, 4, &len);
    free(straight);
    if (!png)
        return JS_ThrowOutOfMemory(ctx);
    JSValue r = JS_NewArrayBufferCopy(ctx, png, (size_t)len);
    free(png);
    return r;
}

// ------------------------------------------------------------------ install
void mvmz_c2d_install(JSContext *ctx, JSValue host)
{
    JSRuntime *rt = JS_GetRuntime(ctx);
    if (!g_surf_class)
        JS_NewClassID(rt, &g_surf_class);
    if (!JS_IsRegisteredClass(rt, g_surf_class))
        JS_NewClass(rt, g_surf_class, &k_surf_def);
    JSValue o = JS_NewObject(ctx);
    static const struct {
        const char *name;
        JSCFunction *fn;
        int n;
    } fns[] = {
        {"surface", c_surface, 4},       {"fillRect", c_fill_rect, 6},   {"clearRect", c_clear_rect, 5},
        {"fillPath", c_fill_path, 6},    {"drawImage", c_draw_image, 10}, {"text", c_text, 7},
        {"measure", c_measure, 2},       {"font", c_font, 4},            {"addFont", c_add_font, 4},
        {"hasFont", c_has_font, 1},      {"getImageData", c_get_image_data, 5},
        {"putImageData", c_put_image_data, 10}, {"encodePNG", c_encode_png, 1},
    };
    for (size_t i = 0; i < sizeof fns / sizeof fns[0]; i++)
        JS_SetPropertyStr(ctx, o, fns[i].name, JS_NewCFunction(ctx, fns[i].fn, fns[i].name, fns[i].n));
    JS_SetPropertyStr(ctx, host, "c2d", o);
}
