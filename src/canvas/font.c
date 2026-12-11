// Fonts for Canvas 2D text on FreeType. See font.h.
//
// Glyphs are rendered unhinted (MV/MZ's M+ fonts carry no hinting; Chrome on Windows positions
// glyphs at fractional offsets), at a quarter-pixel horizontal phase, and cached as pixman a8
// images. Advances are FreeType's linear (unrounded) advances, plus legacy 'kern' pairs.
// Synthetic bold follows Skia: the outline grows by size * (1/24 at 9 px .. 1/32 at 36 px);
// synthetic italic is Skia's 1/4 skew.
#include "canvas/font.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_GLYPH_H
#include FT_OUTLINE_H
#include FT_STROKER_H
#include FT_TRUETYPE_TABLES_H
#include FT_SIZES_H

#include "host/log.h"

#define MAX_FACES 64
#define MAX_CHAIN 16
#define MAX_LIVE 256          // instances holding FreeType sizes at once (least recently used go)
#define MAX_INST (1 << 24)    // instance ids (never reused; the glyph cache key has 24 bits for them)
#define CP_LIMIT 65536        // code point entries before that cache is emptied
#define SUBPX 4

typedef struct {
    char family[96];
    FT_Face face;
    uint8_t *data;
    int weight, italic;
} Face;

typedef struct {
    int nchain;
    int face[MAX_CHAIN];
    FT_Size size[MAX_CHAIN];
    uint8_t fake_bold[MAX_CHAIN], fake_italic[MAX_CHAIN];
    double px;
    double ascent, descent;   // of the first face (CSS px)
    double em_ascent, em_descent;
    // what it was resolved from (kept: the chain is rebuilt after an eviction or a new face)
    char *families;
    int weight, italic, id;
    uint64_t used;   // g_tick of the last use
} Inst;

typedef struct {
    int16_t fi;      // chain index, -1 = no face has it
    uint32_t gid;
    double adv;
    float x0, y0, x1, y1;   // ink box (px, y up)
} CpInfo;

typedef struct {
    pixman_image_t *img;   // a8, NULL for an empty glyph
    int left, top;         // bitmap position from the (integer) pen origin, top = rows above the baseline
    size_t bytes;
} Rendered;

typedef struct {
    uint64_t key;
    void *val;
} HEnt;
typedef struct {
    HEnt *e;
    size_t cap, n;
} HMap;

static FT_Library g_ft;
static Face g_face[MAX_FACES];
static int g_nface;
static Inst **g_inst;    // by id; ids are never reused (JS keeps them)
static int g_ninst, g_cinst;
static HMap g_inst_map;  // Inst.hash -> first Inst with that hash
static int g_live[MAX_LIVE], g_nlive;   // ids whose chain holds FreeType sizes
static uint64_t g_tick;
static HMap g_cp;        // (inst << 21 | cp) -> CpInfo*
static HMap g_glyph;     // see glyph_key -> Rendered*
static size_t g_cache_bytes;
static size_t g_cache_limit = 24u << 20;   // glyph cache flush threshold (bytes)
static FT_Stroker g_stroker;

// ------------------------------------------------------------------ hash map (uint64 -> pointer)
static uint64_t hm_hash(uint64_t k)
{
    k ^= k >> 33;
    k *= 0xff51afd7ed558ccdULL;
    k ^= k >> 33;
    k *= 0xc4ceb9fe1a85ec53ULL;
    return k ^ (k >> 33);
}

static void *hm_get(HMap *m, uint64_t k)
{
    if (!m->cap)
        return NULL;
    k++;
    for (size_t i = hm_hash(k) & (m->cap - 1);; i = (i + 1) & (m->cap - 1)) {
        if (m->e[i].key == k)
            return m->e[i].val;
        if (!m->e[i].key)
            return NULL;
    }
}

static int hm_put(HMap *m, uint64_t k, void *v)
{
    if ((m->n + 1) * 4 >= m->cap * 3) {
        size_t nc = m->cap ? m->cap * 2 : 1024;
        HEnt *ne = calloc(nc, sizeof *ne);
        if (!ne)
            return -1;
        for (size_t i = 0; i < m->cap; i++) {
            if (!m->e[i].key)
                continue;
            size_t j = hm_hash(m->e[i].key) & (nc - 1);
            while (ne[j].key)
                j = (j + 1) & (nc - 1);
            ne[j] = m->e[i];
        }
        free(m->e);
        m->e = ne;
        m->cap = nc;
    }
    k++;
    size_t i = hm_hash(k) & (m->cap - 1);
    while (m->e[i].key && m->e[i].key != k)
        i = (i + 1) & (m->cap - 1);
    if (!m->e[i].key)
        m->n++;
    m->e[i].key = k;
    m->e[i].val = v;
    return 0;
}

static void hm_clear(HMap *m, void (*free_val)(void *))
{
    for (size_t i = 0; i < m->cap; i++)
        if (m->e[i].key && free_val)
            free_val(m->e[i].val);
    free(m->e);
    m->e = NULL;
    m->cap = m->n = 0;
}

static void free_rendered(void *p)
{
    Rendered *r = p;
    if (r->img)
        pixman_image_unref(r->img);
    free(r);
}

// ------------------------------------------------------------------ faces
static int init_ft(void)
{
    if (g_ft)
        return 0;
    if (FT_Init_FreeType(&g_ft)) {
        mvmz_log("font: FreeType init failed");
        return -1;
    }
    FT_Stroker_New(g_ft, &g_stroker);
    return 0;
}

static int face_weight(FT_Face f)
{
    TT_OS2 *os2 = FT_Get_Sfnt_Table(f, FT_SFNT_OS2);
    if (os2 && os2->usWeightClass >= 100 && os2->usWeightClass <= 1000)
        return os2->usWeightClass;
    return (f->style_flags & FT_STYLE_FLAG_BOLD) ? 700 : 400;
}

// Frees an instance's FreeType sizes; inst_get rebuilds the chain on next use. Its code point and
// glyph cache entries stay valid (keyed by instance id; a rebuilt chain is the same chain).
static void chain_release(Inst *in)
{
    for (int k = 0; k < in->nchain; k++)
        FT_Done_Size(in->size[k]);
    in->nchain = -1;
}

int mvmz_font_add(const char *family, const uint8_t *data, size_t len, int weight, int italic)
{
    if (init_ft() || g_nface >= MAX_FACES || !len)
        return -1;
    Face *fc = &g_face[g_nface];
    fc->data = malloc(len);
    if (!fc->data)
        return -1;
    memcpy(fc->data, data, len);
    if (FT_New_Memory_Face(g_ft, fc->data, (FT_Long)len, 0, &fc->face)) {
        free(fc->data);
        fc->data = NULL;
        mvmz_log("font: cannot read the font for \"%s\" (%zu bytes)", family, len);
        return -1;
    }
    if (!FT_IS_SCALABLE(fc->face)) {
        FT_Done_Face(fc->face);
        free(fc->data);
        fc->data = NULL;
        mvmz_log("font: \"%s\" is not a scalable font", family);
        return -1;
    }
    FT_Select_Charmap(fc->face, FT_ENCODING_UNICODE);
    snprintf(fc->family, sizeof fc->family, "%s", family);
    fc->weight = weight > 0 ? weight : face_weight(fc->face);
    fc->italic = italic >= 0 ? italic : !!(fc->face->style_flags & FT_STYLE_FLAG_ITALIC);
    mvmz_log("font: \"%s\" = %s %s (%ld glyphs, weight %d%s)", family, fc->face->family_name ? fc->face->family_name : "?",
             fc->face->style_name ? fc->face->style_name : "", fc->face->num_glyphs, fc->weight, fc->italic ? ", italic" : "");
    // instances resolved before this face existed may now resolve differently: every chain is
    // rebuilt on next use
    for (int i = 0; i < g_nlive; i++)
        chain_release(g_inst[g_live[i]]);
    g_nlive = 0;
    hm_clear(&g_cp, free);
    hm_clear(&g_glyph, free_rendered);
    g_cache_bytes = 0;
    return g_nface++;
}

int mvmz_font_has_family(const char *family)
{
    for (int i = 0; i < g_nface; i++)
        if (!strcasecmp(g_face[i].family, family))
            return 1;
    return 0;
}

// Best face of a family for the weight/style (CSS matching, simplified), or -1.
static int best_face(const char *family, int weight, int italic)
{
    int best = -1, best_score = 0;
    for (int i = 0; i < g_nface; i++) {
        if (strcasecmp(g_face[i].family, family))
            continue;
        int score = abs(g_face[i].weight - weight) + (g_face[i].italic != italic ? 2000 : 0);
        // CSS: for bold requests prefer heavier faces, for normal ones lighter
        if (weight >= 600 && g_face[i].weight < weight)
            score += 500;
        if (weight < 600 && g_face[i].weight > weight)
            score += 500;
        if (best < 0 || score < best_score) {
            best = i;
            best_score = score;
        }
    }
    return best;
}

static int chain_has(const Inst *in, int f)
{
    for (int k = 0; k < in->nchain; k++)
        if (in->face[k] == f)
            return 1;
    return 0;
}

static void chain_add(Inst *in, int f, int weight, int italic)
{
    if (f < 0 || in->nchain >= MAX_CHAIN || chain_has(in, f))
        return;
    int k = in->nchain;
    FT_Face face = g_face[f].face;
    if (FT_New_Size(face, &in->size[k]))
        return;
    FT_Activate_Size(in->size[k]);
    FT_Set_Char_Size(face, 0, (FT_F26Dot6)lround(in->px * 64), 72, 72);
    in->face[k] = f;
    in->fake_bold[k] = weight >= 600 && g_face[f].weight <= 500;
    in->fake_italic[k] = italic && !g_face[f].italic;
    in->nchain++;
}

static void build_chain(Inst *in)
{
    in->nchain = 0;
    const char *p = in->families;
    const int weight = in->weight, italic = in->italic;
    if (in->px <= 0) {   // 0px: no faces, nothing drawn, every metric 0
        in->ascent = in->descent = in->em_ascent = in->em_descent = 0;
        return;
    }
    while (*p) {
        while (*p == ' ' || *p == ',' || *p == '\t')
            p++;
        if (!*p)
            break;
        char name[96];
        size_t n = 0;
        if (*p == '"' || *p == '\'') {
            char q = *p++;
            while (*p && *p != q) {
                if (n + 1 < sizeof name)
                    name[n++] = *p;
                p++;
            }
            if (*p)
                p++;
        } else {
            while (*p && *p != ',') {
                if (n + 1 < sizeof name)
                    name[n++] = *p;
                p++;
            }
            while (n && (name[n - 1] == ' ' || name[n - 1] == '\t'))
                n--;
        }
        name[n] = 0;
        if (n)
            chain_add(in, best_face(name, weight, italic), weight, italic);
    }
    // fallbacks: every other registered family, in registration order
    for (int i = 0; i < g_nface; i++)
        chain_add(in, best_face(g_face[i].family, weight, italic), weight, italic);
    in->ascent = in->px * 0.8;
    in->descent = in->px * 0.2;
    double ta = in->ascent, td = in->descent;
    if (in->nchain) {
        FT_Face f = g_face[in->face[0]].face;
        double s = in->px / f->units_per_EM;
        in->ascent = f->ascender * s;
        in->descent = -f->descender * s;
        ta = in->ascent;
        td = in->descent;
        TT_OS2 *os2 = FT_Get_Sfnt_Table(f, FT_SFNT_OS2);
        if (os2 && os2->version != 0xFFFF && (os2->sTypoAscender || os2->sTypoDescender)) {
            ta = os2->sTypoAscender * s;
            td = -os2->sTypoDescender * s;
        }
    }
    // Blink's NormalizedTypoAscentAndDescent: scaled so ascent + descent is 1 em, in 1/64 px
    in->em_ascent = ta + td > 0 ? round(ta * in->px / (ta + td) * 64) / 64 : in->px * 0.8;
    in->em_descent = round(in->px * 64) / 64 - in->em_ascent;
}

static uint64_t inst_hash(const char *families, double px, int weight, int italic)
{
    uint64_t h = 1469598103934665603ULL;   // FNV-1a over the fields
    for (const char *c = families; *c; c++)
        h = (h ^ (uint8_t)*c) * 1099511628211ULL;
    uint64_t bits;
    memcpy(&bits, &px, sizeof bits);
    h = hm_hash(h ^ bits);
    return hm_hash(h ^ ((uint64_t)weight << 1 | (uint64_t)(italic != 0)));
}

// Builds in's chain, first making room: with MAX_LIVE chains built, the least recently used one is
// released.
static void chain_build_live(Inst *in, int id)
{
    if (g_nlive >= MAX_LIVE) {
        int lru = 0;
        for (int i = 1; i < g_nlive; i++)
            if (g_inst[g_live[i]]->used < g_inst[g_live[lru]]->used)
                lru = i;
        chain_release(g_inst[g_live[lru]]);
        g_live[lru] = g_live[--g_nlive];
    }
    build_chain(in);
    g_live[g_nlive++] = id;
}

int mvmz_font_resolve(const char *families, double px, int weight, int italic)
{
    if (init_ft())
        return -1;
    if (!(px >= 0))   // NaN, negative: the 10px default; 0px is a real (empty) size
        px = 10;
    if (px > 1000)
        px = 1000;
    px = round(px * 10000) / 10000;   // sizes closer than this share an instance
    uint64_t h = inst_hash(families, px, weight, italic);
    Inst *hit = hm_get(&g_inst_map, h);
    if (hit && hit->px == px && hit->weight == weight && hit->italic == italic && !strcmp(hit->families, families))
        return hit->id;
    if (hit)   // a hash collision (or no map entry): look through every instance
        for (int i = 0; i < g_ninst; i++) {
            Inst *in = g_inst[i];
            if (in->px == px && in->weight == weight && in->italic == italic && !strcmp(in->families, families))
                return i;
        }
    if (g_ninst >= MAX_INST) {   // not reachable in practice (16M distinct fonts)
        mvmz_log("font: more than %d font sizes/styles; reusing the first", MAX_INST);
        return 0;
    }
    if (g_ninst == g_cinst) {
        int nc = g_cinst ? g_cinst * 2 : 64;
        Inst **ni = realloc(g_inst, sizeof *ni * nc);
        if (!ni)
            return -1;
        g_inst = ni;
        g_cinst = nc;
    }
    Inst *in = calloc(1, sizeof *in);
    if (!in || !(in->families = strdup(families))) {
        free(in);
        return -1;
    }
    in->px = px;
    in->weight = weight;
    in->italic = italic;
    in->id = g_ninst;
    in->nchain = -1;   // built on first use
    g_inst[g_ninst] = in;
    if (!hit)
        hm_put(&g_inst_map, h, in);
    return g_ninst++;
}

// ------------------------------------------------------------------ glyphs
static Inst *inst_get(int id)
{
    if (id < 0 || id >= g_ninst)
        return NULL;
    Inst *in = g_inst[id];
    in->used = ++g_tick;
    if (in->nchain < 0)   // new, released (least recently used) or faces were added since
        chain_build_live(in, id);
    return in;
}

// Loads glyph gid of chain entry k into the face's slot with synthetic styles applied.
static FT_GlyphSlot load_glyph(Inst *in, int k, uint32_t gid)
{
    FT_Face f = g_face[in->face[k]].face;
    FT_Activate_Size(in->size[k]);
    if (FT_Load_Glyph(f, gid, FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP))
        return NULL;
    FT_GlyphSlot s = f->glyph;
    if (s->format != FT_GLYPH_FORMAT_OUTLINE)
        return s;
    if (in->fake_bold[k]) {
        double t = (in->px - 9) / (36 - 9);
        t = t < 0 ? 0 : t > 1 ? 1 : t;
        double ratio = 1.0 / 24 + t * (1.0 / 32 - 1.0 / 24);
        FT_Outline_Embolden(&s->outline, (FT_Pos)lround(in->px * ratio * 64));
    }
    if (in->fake_italic[k]) {
        FT_Matrix m = {0x10000, 0x4000, 0, 0x10000};
        FT_Outline_Transform(&s->outline, &m);
    }
    return s;
}

static CpInfo *cp_info(Inst *in, int inst, uint32_t cp)
{
    uint64_t key = ((uint64_t)inst << 21) | (cp & 0x1fffff);
    CpInfo *ci = hm_get(&g_cp, key);
    if (ci)
        return ci;
    ci = calloc(1, sizeof *ci);
    if (!ci)
        return NULL;
    ci->fi = -1;
    for (int k = 0; k < in->nchain; k++) {
        FT_UInt g = FT_Get_Char_Index(g_face[in->face[k]].face, cp);
        if (g) {
            ci->fi = (int16_t)k;
            ci->gid = g;
            break;
        }
    }
    // Nobody has it: the first face's .notdef box, as browsers draw. But not for spaces: a
    // browser finds them in a system font (and there are none on the PS4), so they stay blank:
    // a quarter em, an em for the ideographic space and the em quad/space.
    int space = cp == 0x20 || cp == 0xA0 || cp == 0x3000 || (cp >= 0x2000 && cp <= 0x200A) || cp == 0x202F || cp == 0x205F;
    if (ci->fi < 0 && in->nchain && !space) {
        ci->fi = 0;
        ci->gid = 0;
    }
    if (ci->fi >= 0) {
        FT_GlyphSlot s = load_glyph(in, ci->fi, ci->gid);
        if (s) {
            ci->adv = s->linearHoriAdvance / 65536.0;
            if (s->format == FT_GLYPH_FORMAT_OUTLINE) {
                FT_BBox b;
                FT_Outline_Get_CBox(&s->outline, &b);
                ci->x0 = b.xMin / 64.0f;
                ci->y0 = b.yMin / 64.0f;
                ci->x1 = b.xMax / 64.0f;
                ci->y1 = b.yMax / 64.0f;
            }
        }
    } else {
        ci->adv = in->px * (!space ? 0.5 : cp == 0x3000 || cp == 0x2001 || cp == 0x2003 ? 1.0 : cp == 0x2000 || cp == 0x2002 ? 0.5 : 0.25);
    }
    hm_put(&g_cp, key, ci);
    return ci;
}

static double kerning(Inst *in, const CpInfo *a, const CpInfo *b)
{
    if (!a || !b || a->fi < 0 || a->fi != b->fi)
        return 0;
    FT_Face f = g_face[in->face[a->fi]].face;
    if (!FT_HAS_KERNING(f))
        return 0;
    FT_Activate_Size(in->size[a->fi]);
    FT_Vector k;
    if (FT_Get_Kerning(f, a->gid, b->gid, FT_KERNING_UNFITTED, &k))
        return 0;
    return k.x / 64.0;
}

static Rendered *render(Inst *in, int inst, const CpInfo *ci, int phase, double stroke, int join)
{
    int sq = stroke > 0 ? (int)lround(stroke * 16) : 0;
    if (sq > 4095)
        sq = 4095;
    // gid 20 bits | chain index 4 | instance 24 (MAX_INST) | stroke (1/16 px) 12 | join 2 (0-2) | phase 2
    uint64_t key = (uint64_t)(ci->gid & 0xfffff) | ((uint64_t)(ci->fi & 15) << 20) | ((uint64_t)(inst & 0xffffff) << 24) |
                   ((uint64_t)sq << 48) | ((uint64_t)(join & 3) << 60) | ((uint64_t)(phase & 3) << 62);
    Rendered *r = hm_get(&g_glyph, key);
    if (r)
        return r;
    r = calloc(1, sizeof *r);
    if (!r)
        return NULL;
    FT_GlyphSlot s = load_glyph(in, ci->fi, ci->gid);
    if (s && s->format == FT_GLYPH_FORMAT_OUTLINE) {
        FT_Outline_Translate(&s->outline, phase * 64 / SUBPX, 0);
        FT_Glyph g = NULL;
        if (!FT_Get_Glyph(s, &g)) {
            int ok = 1;
            if (sq) {
                static const FT_Stroker_LineJoin joins[3] = {FT_STROKER_LINEJOIN_MITER_FIXED, FT_STROKER_LINEJOIN_ROUND,
                                                             FT_STROKER_LINEJOIN_BEVEL};
                FT_Stroker_Set(g_stroker, (FT_Fixed)lround(stroke * 32), FT_STROKER_LINECAP_ROUND, joins[join % 3], 10 << 16);
                ok = !FT_Glyph_Stroke(&g, g_stroker, 1);
            }
            if (ok && !FT_Glyph_To_Bitmap(&g, FT_RENDER_MODE_NORMAL, NULL, 1)) {
                FT_BitmapGlyph bg = (FT_BitmapGlyph)g;
                FT_Bitmap *bm = &bg->bitmap;
                if (bm->width && bm->rows && bm->pixel_mode == FT_PIXEL_MODE_GRAY) {
                    r->img = pixman_image_create_bits(PIXMAN_a8, bm->width, bm->rows, NULL, 0);
                    if (r->img) {
                        uint8_t *d = (uint8_t *)pixman_image_get_data(r->img);
                        int ds = pixman_image_get_stride(r->img);
                        for (unsigned y = 0; y < bm->rows; y++)
                            memcpy(d + (size_t)y * ds, bm->buffer + (long)y * bm->pitch, bm->width);
                        r->bytes = (size_t)ds * bm->rows;
                    }
                    r->left = bg->left;
                    r->top = bg->top;
                }
            }
            if (g)
                FT_Done_Glyph(g);
        }
    }
    g_cache_bytes += r->bytes + sizeof *r;
    hm_put(&g_glyph, key, r);
    return r;
}

// Empties the code point cache when it is large: only between runs (a run keeps CpInfo pointers).
static void cp_cache_trim(void)
{
    if (g_cp.n > CP_LIMIT)
        hm_clear(&g_cp, free);
}

void mvmz_font_measure(int inst, const uint32_t *cp, int n, MvmzTextMetrics *m)
{
    memset(m, 0, sizeof *m);
    cp_cache_trim();
    Inst *in = inst_get(inst);
    if (!in)
        return;
    m->font_ascent = in->ascent;
    m->font_descent = in->descent;
    m->em_ascent = in->em_ascent;
    m->em_descent = in->em_descent;
    double pen = 0;
    int any = 0;
    double x0 = 0, x1 = 0, y0 = 0, y1 = 0;
    CpInfo *prev = NULL;
    for (int i = 0; i < n; i++) {
        CpInfo *ci = cp_info(in, inst, cp[i]);
        if (!ci)
            continue;
        pen += kerning(in, prev, ci);
        if (ci->x1 > ci->x0) {
            double a = pen + ci->x0, b = pen + ci->x1;
            if (!any || a < x0)
                x0 = a;
            if (!any || b > x1)
                x1 = b;
            if (!any || ci->y0 < y0)
                y0 = ci->y0;
            if (!any || ci->y1 > y1)
                y1 = ci->y1;
            any = 1;
        }
        pen += ci->adv;
        prev = ci;
    }
    m->width = pen;
    if (any) {
        m->left = -x0;
        m->right = x1;
        m->ascent = y1;
        m->descent = -y0;
    }
}

pixman_image_t *mvmz_font_run_mask(int inst, const uint32_t *cp, int n, double stroke, int join, int *ox, int *oy)
{
    Inst *in = inst_get(inst);
    if (!in || !in->nchain || n <= 0)
        return NULL;
    // The caches are emptied here, between runs, never inside render(): the run below keeps
    // pointers to its glyphs until it has composited them. One run may take the cache past the limit.
    cp_cache_trim();
    if (g_cache_bytes > g_cache_limit) {
        hm_clear(&g_glyph, free_rendered);
        g_cache_bytes = 0;
    }
    typedef struct {
        Rendered *r;
        int x;
    } Placed;
    Placed stackbuf[64];
    Placed *pl = n <= 64 ? stackbuf : malloc(sizeof *pl * n);
    if (!pl)
        return NULL;
    int np = 0;
    int bx0 = 0, by0 = 0, bx1 = 0, by1 = 0, any = 0;
    double pen = 0;
    CpInfo *prev = NULL;
    for (int i = 0; i < n; i++) {
        CpInfo *ci = cp_info(in, inst, cp[i]);
        if (!ci)
            continue;
        pen += kerning(in, prev, ci);
        prev = ci;
        if (ci->fi >= 0) {
            double fl = floor(pen);
            int phase = (int)floor((pen - fl) * SUBPX + 0.5);
            int ix = (int)fl;
            if (phase == SUBPX) {
                phase = 0;
                ix++;
            }
            Rendered *r = render(in, inst, ci, phase, stroke, join);
            if (r && r->img) {
                int gx = ix + r->left, gy = -r->top;
                int gw = pixman_image_get_width(r->img), gh = pixman_image_get_height(r->img);
                if (!any || gx < bx0)
                    bx0 = gx;
                if (!any || gy < by0)
                    by0 = gy;
                if (!any || gx + gw > bx1)
                    bx1 = gx + gw;
                if (!any || gy + gh > by1)
                    by1 = gy + gh;
                any = 1;
                pl[np].r = r;
                pl[np].x = ix;
                np++;
            }
        }
        pen += ci->adv;
    }
    pixman_image_t *mask = NULL;
    if (any && bx1 - bx0 < 32768 && by1 - by0 < 32768) {
        mask = pixman_image_create_bits(PIXMAN_a8, bx1 - bx0, by1 - by0, NULL, 0);
        if (mask) {
            for (int i = 0; i < np; i++) {
                Rendered *r = pl[i].r;
                pixman_image_composite32(PIXMAN_OP_ADD, r->img, NULL, mask, 0, 0, 0, 0, pl[i].x + r->left - bx0,
                                         -r->top - by0, pixman_image_get_width(r->img), pixman_image_get_height(r->img));
            }
            *ox = -bx0;
            *oy = -by0;
        }
    }
    if (pl != stackbuf)
        free(pl);
    return mask;
}

int mvmz_font_utf8_to_cps(const char *s, size_t len, uint32_t **out)
{
    uint32_t *o = malloc(sizeof *o * (len + 1));
    if (!o) {
        *out = NULL;
        return 0;
    }
    int n = 0;
    const uint8_t *p = (const uint8_t *)s, *e = p + len;
    while (p < e) {
        uint32_t c = *p++;
        if (c >= 0xf0 && p + 2 < e) {
            c = ((c & 7) << 18) | ((p[0] & 63u) << 12) | ((p[1] & 63u) << 6) | (p[2] & 63u);
            p += 3;
        } else if (c >= 0xe0 && p + 1 < e) {
            c = ((c & 15) << 12) | ((p[0] & 63u) << 6) | (p[1] & 63u);
            p += 2;
        } else if (c >= 0xc0 && p < e) {
            c = ((c & 31) << 6) | (p[0] & 63u);
            p += 1;
        }
        // canvas text: tab, LF, FF, CR (and VT) are drawn as spaces
        if (c == 9 || c == 10 || c == 11 || c == 12 || c == 13)
            c = 32;
        o[n++] = c;
    }
    *out = o;
    return n;
}

size_t mvmz_font_cache_bytes(void)
{
    return g_cache_bytes;
}

void mvmz_font_set_cache_limit(size_t bytes)
{
    g_cache_limit = bytes;
}
