#pragma once
// Fonts for Canvas 2D text (DESIGN 5.3, 5.10): faces registered by the page (@font-face, FontFace)
// rendered with FreeType. A "font instance" is what a CSS font string resolves to: a chain of faces
// (the families asked for, then every other registered family as fallback), a pixel size, and
// synthetic bold/italic where the chosen face lacks them (as Chrome/Skia do).
#include <stddef.h>
#include <stdint.h>

#include "pixman.h"

typedef struct {
    double width;                   // advance width of the run (CSS px)
    double left, right;             // actual bounding box: ink extent from the pen origin (left >= 0 is to the left)
    double ascent, descent;         // ink above / below the baseline
    double font_ascent, font_descent;   // the first face's ascent/descent (hanging, ideographic)
    double em_ascent, em_descent;       // em box: typo metrics scaled to 1 em (top, middle, bottom)
} MvmzTextMetrics;

// Registers a face (TrueType/OpenType/WOFF bytes, copied). weight 0 = read from the font,
// italic -1 = read from the font. Returns the face number, or -1 if FreeType cannot read it.
int mvmz_font_add(const char *family, const uint8_t *data, size_t len, int weight, int italic);
// 1 if a face of this family (case-insensitive) is registered.
int mvmz_font_has_family(const char *family);
// Resolves a CSS family list ("GameFont, sans-serif", quotes allowed), size in px, weight
// 100-900, italic 0/1 to an instance id (cached).
int mvmz_font_resolve(const char *families, double px, int weight, int italic);
void mvmz_font_measure(int inst, const uint32_t *cp, int n, MvmzTextMetrics *m);
// 8-bit coverage of the run, filled glyphs (stroke <= 0) or their outline of that width
// (join: 0 miter, 1 round, 2 bevel). The pen origin (baseline, x = 0) is at (*ox, *oy) inside
// the mask. NULL if nothing is drawn (empty run, no faces). Caller unrefs.
pixman_image_t *mvmz_font_run_mask(int inst, const uint32_t *cp, int n, double stroke, int join, int *ox, int *oy);
// Decodes UTF-8 into code points the way canvas text sees them (tab/newline/etc. become spaces).
// Returns the count; *out is malloc'd (caller frees).
int mvmz_font_utf8_to_cps(const char *s, size_t len, uint32_t **out);
// Glyph cache statistics (bytes held), for the counters.
size_t mvmz_font_cache_bytes(void);
// Glyph cache size at which it is emptied (default 24 MB); for tests and tuning.
void mvmz_font_set_cache_limit(size_t bytes);
