// Native UI drawing (see ui_gl.h).
#include "ui/ui_gl.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "canvas/font.h"
#include "gl/gl.h"
#include "host/fileio.h"
#include "host/log.h"
#include "stb/stb_image.h"

#define FAMILIES "Inter, WenQuanYi Micro Hei"

// ------------------------------------------------------------------ shader
// One program. Modes: 0 rounded box fill (gradient top->bottom), 1 border ring, 2 alpha texture
// (text) tinted, 3 RGBA texture (straight alpha) clipped to the rounded box. uSoft is the edge
// width in pixels (1 = anti-aliasing, more = blur for shadows).
static const char *k_vs =
    "attribute vec2 aPos; uniform vec4 uQuad; uniform vec2 uView; varying vec2 vP; varying vec2 vUv;\n"
    "void main() { vUv = aPos; vP = uQuad.xy + aPos * uQuad.zw;\n"
    "  gl_Position = vec4(vP.x / uView.x * 2.0 - 1.0, 1.0 - vP.y / uView.y * 2.0, 0.0, 1.0); }\n";
static const char *k_fs =
    "precision highp float; varying vec2 vP; varying vec2 vUv;\n"
    "uniform vec4 uRect; uniform float uRadius, uSoft, uBorder, uAlpha; uniform int uMode;\n"
    "uniform vec4 uTop, uBot; uniform sampler2D uTex; uniform vec4 uUv;\n"
    "float box(vec2 p) { vec2 c = uRect.xy + uRect.zw * 0.5; vec2 q = abs(p - c) - (uRect.zw * 0.5 - uRadius);\n"
    "  return length(max(q, 0.0)) + min(max(q.x, q.y), 0.0) - uRadius; }\n"
    "float cov(float d) { return clamp(0.5 - d / uSoft, 0.0, 1.0); }\n"
    "void main() {\n"
    "  float d = box(vP);\n"
    "  float t = clamp((vP.y - uRect.y) / max(uRect.w, 1.0), 0.0, 1.0);\n"
    "  vec4 col = mix(uTop, uBot, t);\n"   // straight alpha
    "  float a;\n"
    "  if (uMode == 0) a = cov(d);\n"
    "  else if (uMode == 1) a = cov(d) * (1.0 - cov(d + uBorder));\n"
    "  else if (uMode == 2) { a = texture2D(uTex, uUv.xy + vUv * uUv.zw).a; }\n"
    "  else { vec4 s = texture2D(uTex, uUv.xy + vUv * uUv.zw); col = vec4(s.rgb, s.a * col.a); a = cov(d); }\n"
    "  float al = col.a * a * uAlpha;\n"
    "  gl_FragColor = vec4(col.rgb * al, al);\n"
    "}\n";

static GLuint g_prog, g_vbo;
static GLint u_quad, u_view, u_rect, u_radius, u_soft, u_border, u_alpha, u_mode, u_top, u_bot, u_uv;
static int g_fbw, g_fbh;
static float g_scale = 1;   // design px -> target px

typedef struct {
    float dx, dy, s, alpha;
} Xf;
static Xf g_xf[16] = {{0, 0, 1, 1}};
static int g_nxf;

static GLuint compile(GLenum type, const char *src)
{
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512] = "";
        glGetShaderInfoLog(s, sizeof log, NULL, log);
        mvmz_log("ui: shader: %s", log);
    }
    return s;
}

int ui_init(void)
{
    if (g_prog)
        return 0;
    GLuint v = compile(GL_VERTEX_SHADER, k_vs), f = compile(GL_FRAGMENT_SHADER, k_fs);
    g_prog = glCreateProgram();
    glAttachShader(g_prog, v);
    glAttachShader(g_prog, f);
    glBindAttribLocation(g_prog, 0, "aPos");
    glLinkProgram(g_prog);
    glDeleteShader(v);
    glDeleteShader(f);
    GLint ok = 0;
    glGetProgramiv(g_prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        mvmz_log("ui: program failed to link");
        glDeleteProgram(g_prog);
        g_prog = 0;
        return -1;
    }
#define U(n) glGetUniformLocation(g_prog, n)
    u_quad = U("uQuad"), u_view = U("uView"), u_rect = U("uRect"), u_radius = U("uRadius");
    u_soft = U("uSoft"), u_border = U("uBorder"), u_alpha = U("uAlpha"), u_mode = U("uMode");
    u_top = U("uTop"), u_bot = U("uBot"), u_uv = U("uUv");
    glUseProgram(g_prog);
    glUniform1i(U("uTex"), 0);
#undef U
    static const GLfloat quad[] = {0, 0, 1, 0, 0, 1, 1, 1};
    glGenBuffers(1, &g_vbo);
    glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof quad, quad, GL_STATIC_DRAW);
    return 0;
}

void ui_begin(int fbw, int fbh)
{
    g_fbw = fbw;
    g_fbh = fbh;
    g_scale = fminf(fbw / 1920.0f, fbh / 1080.0f);
    g_nxf = 0;
    g_xf[0] = (Xf){0, 0, 1, 1};
    glViewport(0, 0, fbw, fbh);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_STENCIL_TEST);
    glDisable(GL_CULL_FACE);
    glColorMask(1, 1, 1, 1);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glUseProgram(g_prog);
    glUniform2f(u_view, (GLfloat)fbw, (GLfloat)fbh);
    glBindBuffer(GL_ARRAY_BUFFER, g_vbo);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
    glActiveTexture(GL_TEXTURE0);
}

void ui_end(void)
{
    glDisableVertexAttribArray(0);
}

void ui_clear(UiColor c)
{
    glClearColor(c.r, c.g, c.b, c.a);
    glClear(GL_COLOR_BUFFER_BIT);
}

void ui_push(float dx, float dy, float s, float cx, float cy, float alpha)
{
    if (g_nxf + 1 >= 16)
        return;
    Xf p = g_xf[g_nxf];
    // new point = p(dx + cx + (x - cx) * s): compose with the parent
    Xf n;
    n.s = p.s * s;
    n.dx = p.dx + p.s * (dx + cx - cx * s);
    n.dy = p.dy + p.s * (dy + cy - cy * s);
    n.alpha = p.alpha * alpha;
    g_xf[++g_nxf] = n;
}

void ui_pop(void)
{
    if (g_nxf > 0)
        g_nxf--;
}

// design rect -> target pixels
static void map(float x, float y, float w, float h, float *o)
{
    const Xf *t = &g_xf[g_nxf];
    float s = t->s * g_scale;
    float ox = (g_fbw - 1920 * g_scale) / 2, oy = (g_fbh - 1080 * g_scale) / 2;
    o[0] = ox + (t->dx + x * t->s) * g_scale;
    o[1] = oy + (t->dy + y * t->s) * g_scale;
    o[2] = w * s;
    o[3] = h * s;
}

static float cur_scale(void)
{
    return g_xf[g_nxf].s * g_scale;
}

static void draw(int mode, const float *r, float radius, float soft, float border, float pad, UiColor top, UiColor bot)
{
    float a = g_xf[g_nxf].alpha;
    if (a <= 0.002f || (top.a <= 0 && bot.a <= 0 && mode < 3))
        return;
    glUniform1i(u_mode, mode);
    glUniform4f(u_rect, r[0], r[1], r[2], r[3]);
    glUniform4f(u_quad, r[0] - pad, r[1] - pad, r[2] + 2 * pad, r[3] + 2 * pad);
    float rad = fminf(radius, fminf(r[2], r[3]) / 2);
    glUniform1f(u_radius, rad < 0 ? 0 : rad);
    glUniform1f(u_soft, soft);
    glUniform1f(u_border, border);
    glUniform1f(u_alpha, a);
    glUniform4f(u_top, top.r, top.g, top.b, top.a);
    glUniform4f(u_bot, bot.r, bot.g, bot.b, bot.a);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
}

void ui_rect(float x, float y, float w, float h, float radius, UiColor top, UiColor bottom)
{
    float r[4];
    map(x, y, w, h, r);
    draw(0, r, radius * cur_scale(), 1, 0, 1, top, bottom);
}

void ui_border(float x, float y, float w, float h, float radius, float width, UiColor c)
{
    float r[4];
    map(x, y, w, h, r);
    draw(1, r, radius * cur_scale(), 1, width * cur_scale(), 1, c, c);
}

void ui_shadow(float x, float y, float w, float h, float radius, float blur, UiColor c)
{
    float r[4];
    map(x, y, w, h, r);
    float b = blur * cur_scale();
    draw(0, r, radius * cur_scale() + b / 2, b < 1 ? 1 : b, 0, b, c, c);
}

void ui_circle(float cx, float cy, float rad, float soft, UiColor c)
{
    float r[4];
    map(cx - rad, cy - rad, rad * 2, rad * 2, r);
    float s = soft * cur_scale();
    draw(0, r, r[2] / 2, s < 1 ? 1 : s, 0, s, c, c);
}

// ------------------------------------------------------------------ images
UiImage ui_image_rgba(const uint8_t *rgba, int w, int h)
{
    UiImage im = {0, w, h};
    glGenTextures(1, &im.tex);
    glBindTexture(GL_TEXTURE_2D, im.tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
    return im;
}

// Box-filters an RGBA image down by an integer factor (icons are drawn much smaller than 512 px;
// GLES2 mipmaps need power-of-two sizes).
static uint8_t *shrink(const uint8_t *src, int w, int h, int f, int *ow, int *oh)
{
    int nw = w / f, nh = h / f;
    uint8_t *d = malloc((size_t)nw * nh * 4);
    if (!d)
        return NULL;
    for (int y = 0; y < nh; y++)
        for (int x = 0; x < nw; x++) {
            unsigned acc[4] = {0, 0, 0, 0}, wsum = 0;
            for (int yy = 0; yy < f; yy++)
                for (int xx = 0; xx < f; xx++) {
                    const uint8_t *p = src + ((size_t)(y * f + yy) * w + (x * f + xx)) * 4;
                    // premultiplied average, so transparent pixels do not darken the edges
                    acc[0] += p[0] * p[3];
                    acc[1] += p[1] * p[3];
                    acc[2] += p[2] * p[3];
                    acc[3] += p[3];
                    wsum++;
                }
            uint8_t *q = d + ((size_t)y * nw + x) * 4;
            q[3] = (uint8_t)(acc[3] / wsum);
            for (int c = 0; c < 3; c++)
                q[c] = acc[3] ? (uint8_t)(acc[c] / acc[3]) : 0;
        }
    *ow = nw;
    *oh = nh;
    return d;
}

UiImage ui_image_file(const char *path)
{
    UiImage im = {0, 0, 0};
    size_t len;
    uint8_t *data = mvmz_read_file(path, &len);
    if (!data)
        return im;
    int w, h, n;
    uint8_t *px = stbi_load_from_memory(data, (int)len, &w, &h, &n, 4);
    free(data);
    if (!px)
        return im;
    int f = 1;
    while (w / (f * 2) >= 256 && h / (f * 2) >= 256)
        f *= 2;
    if (f > 1) {
        int nw, nh;
        uint8_t *s = shrink(px, w, h, f, &nw, &nh);
        if (s) {
            stbi_image_free(px);
            im = ui_image_rgba(s, nw, nh);
            free(s);
            return im;
        }
    }
    im = ui_image_rgba(px, w, h);
    stbi_image_free(px);
    return im;
}

void ui_image_free(UiImage *im)
{
    if (im->tex)
        glDeleteTextures(1, &im->tex);
    im->tex = 0;
}

void ui_image(const UiImage *im, float x, float y, float w, float h, float radius, float alpha)
{
    if (!im->tex)
        return;
    float r[4];
    map(x, y, w, h, r);
    glBindTexture(GL_TEXTURE_2D, im->tex);
    glUniform4f(u_uv, 0, 0, 1, 1);
    UiColor c = {1, 1, 1, alpha};
    draw(3, r, radius * cur_scale(), 1, 0, 0, c, c);
}

void ui_texture(unsigned tex, float x, float y, float w, float h, int flip_y, int smooth, float alpha)
{
    float r[4];
    map(x, y, w, h, r);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, smooth ? GL_LINEAR : GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, smooth ? GL_LINEAR : GL_NEAREST);
    if (flip_y)
        glUniform4f(u_uv, 0, 1, 1, -1);
    else
        glUniform4f(u_uv, 0, 0, 1, 1);
    UiColor c = {1, 1, 1, alpha};
    draw(3, r, 0, 1, 0, 0, c, c);
}

// ------------------------------------------------------------------ fonts and text
int ui_fonts_load(const char *dir)
{
    static const struct {
        const char *file, *family;
        int weight;
    } k[] = {
        {"Inter-Regular.ttf", "Inter", 400},
        {"Inter-SemiBold.ttf", "Inter", 600},
        {"Inter-Bold.ttf", "Inter", 700},
        {"wqymicrohei.ttf", "WenQuanYi Micro Hei", 400},
    };
    int ok = 0;
    for (size_t i = 0; i < sizeof k / sizeof k[0]; i++) {
        char path[600];
        snprintf(path, sizeof path, "%s/%s", dir, k[i].file);
        size_t len;
        uint8_t *d = mvmz_read_file(path, &len);
        if (!d) {
            if (i < 3)
                mvmz_log("ui: font %s missing", path);
            continue;
        }
        if (mvmz_font_add(k[i].family, d, len, k[i].weight, 0) >= 0 && i < 3)
            ok++;
        free(d);
    }
    return ok ? 0 : -1;
}

typedef struct {
    char *s;
    float px;
    int weight;
    GLuint tex;
    int w, h, ox, oy;   // texture size; pen origin inside it
    float adv;          // advance width (target px)
    unsigned used;
} TextEnt;

#define NTEXT 192
static TextEnt g_text[NTEXT];
static unsigned g_frame_no;

static TextEnt *text_get(const char *s, float px, int weight)
{
    TextEnt *free_e = NULL, *old = NULL;
    for (int i = 0; i < NTEXT; i++) {
        TextEnt *e = &g_text[i];
        if (!e->s) {
            if (!free_e)
                free_e = e;
            continue;
        }
        if (e->px == px && e->weight == weight && !strcmp(e->s, s)) {
            e->used = g_frame_no;
            return e;
        }
        if (!old || e->used < old->used)
            old = e;
    }
    TextEnt *e = free_e ? free_e : old;
    if (e->s) {
        free(e->s);
        if (e->tex)
            glDeleteTextures(1, &e->tex);
    }
    memset(e, 0, sizeof *e);
    e->s = strdup(s);
    e->px = px;
    e->weight = weight;
    e->used = g_frame_no;
    uint32_t *cp;
    int n = mvmz_font_utf8_to_cps(s, strlen(s), &cp);
    int inst = mvmz_font_resolve(FAMILIES, px, weight, 0);
    MvmzTextMetrics m;
    mvmz_font_measure(inst, cp, n, &m);
    e->adv = (float)m.width;
    pixman_image_t *mask = mvmz_font_run_mask(inst, cp, n, 0, 0, &e->ox, &e->oy);
    free(cp);
    if (!mask)
        return e;
    int w = pixman_image_get_width(mask), h = pixman_image_get_height(mask);
    int stride = pixman_image_get_stride(mask);
    const uint8_t *bits = (const uint8_t *)pixman_image_get_data(mask);
    uint8_t *tight = malloc((size_t)w * h);
    if (tight) {
        for (int y = 0; y < h; y++)
            memcpy(tight + (size_t)y * w, bits + (size_t)y * stride, (size_t)w);
        glGenTextures(1, &e->tex);
        glBindTexture(GL_TEXTURE_2D, e->tex);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_ALPHA, w, h, 0, GL_ALPHA, GL_UNSIGNED_BYTE, tight);
        free(tight);
        e->w = w;
        e->h = h;
    }
    pixman_image_unref(mask);
    return e;
}

void ui_text_cache_trim(void)
{
    g_frame_no++;
    for (int i = 0; i < NTEXT; i++) {
        TextEnt *e = &g_text[i];
        if (e->s && g_frame_no - e->used > 600) {
            free(e->s);
            if (e->tex)
                glDeleteTextures(1, &e->tex);
            memset(e, 0, sizeof *e);
        }
    }
}

// advance width of s at target size tpx (no texture)
static float measure(const char *s, size_t len, float tpx, int weight)
{
    uint32_t *cp;
    int n = mvmz_font_utf8_to_cps(s, len, &cp);
    MvmzTextMetrics m;
    mvmz_font_measure(mvmz_font_resolve(FAMILIES, tpx, weight, 0), cp, n, &m);
    free(cp);
    return (float)m.width;
}

float ui_text_width(const char *s, float px, int weight)
{
    float sc = cur_scale() > 0 ? cur_scale() : 1;
    return measure(s, strlen(s), roundf(px * sc * 4) / 4, weight) / sc;
}

// The longest prefix of s (whole UTF-8 characters, trailing spaces dropped) that fits max_w with
// an ellipsis appended. malloc'd.
static char *ellipsize(const char *s, float px, int weight, float max_w)
{
    size_t n = strlen(s);
    size_t *starts = malloc((n + 1) * sizeof *starts);
    char *buf = malloc(n + 4);
    if (!starts || !buf) {
        free(starts);
        free(buf);
        return NULL;
    }
    int nc = 0;   // character boundaries 0 .. nc-1
    for (size_t i = 0; i <= n; i++)
        if (i == n || ((unsigned char)s[i] & 0xC0) != 0x80)
            starts[nc++] = i;
    float sc = cur_scale() > 0 ? cur_scale() : 1;
    float tpx = roundf(px * sc * 4) / 4;
    int lo = 0, hi = nc - 1;   // the answer is a boundary index in [lo, hi]
    while (lo < hi) {
        int mid = (lo + hi + 1) / 2;
        memcpy(buf, s, starts[mid]);
        strcpy(buf + starts[mid], "\xE2\x80\xA6");
        if (measure(buf, strlen(buf), tpx, weight) / sc <= max_w)
            lo = mid;
        else
            hi = mid - 1;
    }
    size_t cut = starts[lo];
    while (cut > 0 && s[cut - 1] == ' ')
        cut--;
    memcpy(buf, s, cut);
    strcpy(buf + cut, "\xE2\x80\xA6");
    free(starts);
    return buf;
}

float ui_text(const char *s, float x, float y, float px, int weight, UiColor c, int align, float max_w)
{
    if (!s || !*s)
        return 0;
    char *shortened = NULL;
    if (max_w > 0 && ui_text_width(s, px, weight) > max_w)
        s = shortened = ellipsize(s, px, weight, max_w);
    if (!s)
        return 0;
    float sc = cur_scale();
    // render at the final pixel size (crisp); snap the size to quarter pixels to share textures
    float tpx = roundf(px * sc * 4) / 4;
    TextEnt *e = text_get(s, tpx, weight);
    float w = e->adv / sc;
    if (align == UI_CENTER)
        x -= w / 2;
    else if (align == UI_RIGHT)
        x -= w;
    if (e->tex) {
        float r[4];
        map(x, y, 0, 0, r);
        // whole target pixels for the pen origin (crisp at rest)
        float tx = roundf(r[0]) - e->ox, ty = roundf(r[1]) - e->oy;
        float rr[4] = {tx, ty, (float)e->w, (float)e->h};
        glBindTexture(GL_TEXTURE_2D, e->tex);
        glUniform4f(u_uv, 0, 0, 1, 1);
        draw(2, rr, 0, 1, 0, 0, c, c);
    }
    free(shortened);
    return w;
}
