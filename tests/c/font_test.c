// Tests for the FreeType font layer (src/canvas/font.c), built with AddressSanitizer so that a
// freed glyph read during a run fails at once. Uses the fixture's DejaVu Sans Mono.
// Prints "RESULT: all N passed" on success.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "canvas/font.h"

static int g_pass, g_fail;
static void check(const char *name, int ok)
{
    printf("%s %s\n", ok ? "ok" : "FAIL", name);
    if (ok)
        g_pass++;
    else
        g_fail++;
}

static uint8_t *read_file(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc((size_t)n);
    if (b && fread(b, 1, (size_t)n, f) != (size_t)n) {
        free(b);
        b = NULL;
    }
    fclose(f);
    *len = (size_t)n;
    return b;
}

static int n_cps(const char *s, uint32_t **cp)
{
    return mvmz_font_utf8_to_cps(s, strlen(s), cp);
}

// Mask of a run as bytes (w*h, rows packed) plus its size and origin; caller frees.
static uint8_t *mask_bytes(int inst, const char *text, double stroke, int *w, int *h, int *ox, int *oy)
{
    uint32_t *cp;
    int n = n_cps(text, &cp);
    pixman_image_t *m = mvmz_font_run_mask(inst, cp, n, stroke, 0, ox, oy);
    free(cp);
    if (!m)
        return NULL;
    *w = pixman_image_get_width(m);
    *h = pixman_image_get_height(m);
    uint8_t *out = malloc((size_t)*w * *h), *d = (uint8_t *)pixman_image_get_data(m);
    int st = pixman_image_get_stride(m);
    for (int y = 0; y < *h; y++)
        memcpy(out + (size_t)y * *w, d + (size_t)y * st, (size_t)*w);
    pixman_image_unref(m);
    return out;
}

static int same_mask(int inst_a, int inst_b, const char *text, double stroke)
{
    int wa, ha, xa, ya, wb, hb, xb, yb;
    uint8_t *a = mask_bytes(inst_a, text, stroke, &wa, &ha, &xa, &ya);
    uint8_t *b = mask_bytes(inst_b, text, stroke, &wb, &hb, &xb, &yb);
    int ok = a && b && wa == wb && ha == hb && xa == xb && ya == yb && !memcmp(a, b, (size_t)wa * ha);
    free(a);
    free(b);
    return ok;
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    const char *path = argc > 1 ? argv[1] : "tests/api/fixture/fonts/DejaVuSansMono.ttf";
    size_t len;
    uint8_t *data = read_file(path, &len);
    if (!data) {
        printf("FAIL cannot read %s\n", path);
        return 1;
    }
    check("font added", mvmz_font_add("Mono", data, len, 0, -1) == 0);
    free(data);
    int inst = mvmz_font_resolve("Mono", 20, 400, 0);
    check("instance resolved", inst >= 0);

    // Review finding 1: the glyph cache must not be flushed while a run holds its glyphs.
    // Reference masks with the normal cache, then the same runs with a limit of 0 bytes, so that
    // every new glyph finds the cache "full".
    int w, h, ox, oy;
    uint8_t *ref = mask_bytes(inst, "Glyph cache AVWQ", 0, &w, &h, &ox, &oy);
    uint8_t *ref_s = mask_bytes(inst, "stroked text", 2, &w, &h, &ox, &oy);
    check("reference masks", ref && ref_s);
    free(ref);
    free(ref_s);
    int fresh = mvmz_font_resolve("Mono", 21, 400, 0);   // new glyphs, nothing of this size cached yet
    mvmz_font_set_cache_limit(0);
    int ref21 = mvmz_font_resolve("Mono", 21, 400, 0);
    check("same instance for the same font", ref21 == fresh);
    uint8_t *small = mask_bytes(fresh, "Glyph cache AVWQ", 0, &w, &h, &ox, &oy);
    check("run drawn with a full cache", small != NULL);
    free(small);
    uint8_t *small_s = mask_bytes(fresh, "stroked text", 2, &w, &h, &ox, &oy);
    check("stroked run drawn with a full cache", small_s != NULL);
    free(small_s);
    // and a full cache gives the same pixels as a roomy one
    mvmz_font_set_cache_limit((size_t)-1);
    int wa, ha, xa, ya;
    uint8_t *roomy = mask_bytes(fresh, "Glyph cache AVWQ", 0, &wa, &ha, &xa, &ya);
    mvmz_font_set_cache_limit(0);
    uint8_t *tight = mask_bytes(fresh, "Glyph cache AVWQ", 0, &w, &h, &ox, &oy);
    check("full cache draws the same pixels", roomy && tight && wa == w && ha == h && xa == ox && ya == oy &&
                                                  !memcmp(roomy, tight, (size_t)w * h));
    free(roomy);
    free(tight);
    check("cache shrinks back under the limit", mvmz_font_cache_bytes() < 64 * 1024);
    mvmz_font_set_cache_limit((size_t)-1);

    // Review finding 8: many font sizes, long family lists. DejaVu Sans Mono's advance is
    // 1233/2048 em, so "abcd" is 4 * px * that wide.
    const double MONO = 1233.0 / 2048;
    uint32_t *abcd;
    int nab = n_cps("abcd", &abcd);
    MvmzTextMetrics m;
    int first = mvmz_font_resolve("Mono", 7.25, 400, 0);
    uint8_t *first_mask = mask_bytes(first, "abcd", 0, &w, &h, &ox, &oy);
    int all_distinct = 1, all_right = 1, last = -1;
    for (int i = 0; i < 1500; i++) {
        double px = 8 + i / 64.0;   // FreeType sizes are in 1/64 px
        int id = mvmz_font_resolve("Mono", px, 400, 0);
        if (id == first || id == last || id < 0)
            all_distinct = 0;
        last = id;
        mvmz_font_measure(id, abcd, nab, &m);
        if (fabs(m.width - 4 * px * MONO) > 1e-3)
            all_right = 0;
    }
    check("1500 more sizes each get their own instance", all_distinct);
    check("and each measures at its own size", all_right);
    mvmz_font_measure(first, abcd, nab, &m);
    check("the first size still measures right", fabs(m.width - 4 * 7.25 * MONO) < 1e-3);
    int w2, h2, ox2, oy2;
    uint8_t *again = mask_bytes(first, "abcd", 0, &w2, &h2, &ox2, &oy2);
    check("and draws the same pixels", first_mask && again && w == w2 && h == h2 && ox == ox2 && oy == oy2 &&
                                           !memcmp(first_mask, again, (size_t)w * h));
    free(first_mask);
    free(again);
    check("same font, same instance", mvmz_font_resolve("Mono", 8.5, 400, 0) == mvmz_font_resolve("Mono", 8.5, 400, 0));

    char longfam[400] = "Mono";
    for (int i = 0; i < 12; i++)
        strcat(longfam, ", \"Some Missing Family\"");
    check("family list longer than 200 bytes", strlen(longfam) > 200);
    int l10 = mvmz_font_resolve(longfam, 10, 400, 0), l20 = mvmz_font_resolve(longfam, 20, 400, 0);
    check("long family list: two sizes, two instances", l10 != l20);
    mvmz_font_measure(l20, abcd, nab, &m);
    check("long family list: measured at its size", fabs(m.width - 4 * 20 * MONO) < 1e-3);
    // adding a face makes every instance re-resolve
    size_t len2;
    uint8_t *data2 = read_file(path, &len2);
    check("second face added", data2 && mvmz_font_add("Other", data2, len2, 0, -1) >= 0);
    free(data2);
    mvmz_font_measure(l20, abcd, nab, &m);
    check("long family list: still measured after a face is added", fabs(m.width - 4 * 20 * MONO) < 1e-3);
    uint8_t *lm = mask_bytes(l20, "abcd", 0, &w, &h, &ox, &oy);
    check("long family list: still drawn after a face is added", lm != NULL);
    free(lm);

    // minor finding: 0px draws and measures nothing (NaN and negative sizes are 10px)
    int z = mvmz_font_resolve("Mono", 0, 400, 0);
    mvmz_font_measure(z, abcd, nab, &m);
    check("0px: width 0", m.width == 0 && m.ascent == 0 && m.descent == 0);
    uint8_t *zm = mask_bytes(z, "abcd", 0, &w, &h, &ox, &oy);
    check("0px: nothing drawn", zm == NULL);
    free(zm);
    mvmz_font_measure(mvmz_font_resolve("Mono", NAN, 400, 0), abcd, nab, &m);
    check("NaN px: 10px", fabs(m.width - 40 * MONO) < 1e-3);
    free(abcd);

    if (g_fail) {
        printf("RESULT: %d failed, %d passed\n", g_fail, g_pass);
        return 1;
    }
    printf("RESULT: all %d passed\n", g_pass);
    return 0;
}
