// Phase 1 spike: GL probe. Logs what the GLES2 implementation offers (Piglet on PS4, Mesa on PC),
// compiles shader programs on request (the headless run hands over every program the game
// links), and measures texture upload bandwidth and sprite-batch draw throughput.
#include "spike/glprobe.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gl/gl.h"
#include "gl/glctx.h"
#include "host/clock.h"
#include "host/log.h"
#include "webgl/webgl.h"

// ------------------------------------------------------------------ info
void glprobe_info(void)
{
    mvmz_log("GL vendor:   %s", (const char *)glGetString(GL_VENDOR));
    mvmz_log("GL renderer: %s", (const char *)glGetString(GL_RENDERER));
    mvmz_log("GL version:  %s", (const char *)glGetString(GL_VERSION));
    mvmz_log("GLSL:        %s", (const char *)glGetString(GL_SHADING_LANGUAGE_VERSION));
    const char *ext = (const char *)glGetString(GL_EXTENSIONS);
    mvmz_log("GL extensions (%zu chars):", ext ? strlen(ext) : 0);
    // one extension per line keeps klog lines short
    if (ext) {
        char name[128];
        const char *p = ext;
        while (*p) {
            while (*p == ' ')
                p++;
            size_t n = strcspn(p, " ");
            if (!n)
                break;
            snprintf(name, sizeof name, "%.*s", (int)(n < sizeof name ? n : sizeof name - 1), p);
            mvmz_log("  ext %s", name);
            p += n;
        }
    }
    static const struct {
        GLenum e;
        const char *n;
        int count;
    } ints[] = {
        {GL_MAX_TEXTURE_SIZE, "MAX_TEXTURE_SIZE", 1},
        {GL_MAX_TEXTURE_IMAGE_UNITS, "MAX_TEXTURE_IMAGE_UNITS", 1},
        {GL_MAX_COMBINED_TEXTURE_IMAGE_UNITS, "MAX_COMBINED_TEXTURE_IMAGE_UNITS", 1},
        {GL_MAX_VERTEX_TEXTURE_IMAGE_UNITS, "MAX_VERTEX_TEXTURE_IMAGE_UNITS", 1},
        {GL_MAX_VERTEX_ATTRIBS, "MAX_VERTEX_ATTRIBS", 1},
        {GL_MAX_VERTEX_UNIFORM_VECTORS, "MAX_VERTEX_UNIFORM_VECTORS", 1},
        {GL_MAX_FRAGMENT_UNIFORM_VECTORS, "MAX_FRAGMENT_UNIFORM_VECTORS", 1},
        {GL_MAX_VARYING_VECTORS, "MAX_VARYING_VECTORS", 1},
        {GL_MAX_RENDERBUFFER_SIZE, "MAX_RENDERBUFFER_SIZE", 1},
        {GL_MAX_VIEWPORT_DIMS, "MAX_VIEWPORT_DIMS", 2},
        {GL_STENCIL_BITS, "STENCIL_BITS", 1},
        {GL_DEPTH_BITS, "DEPTH_BITS", 1},
        {GL_ALPHA_BITS, "ALPHA_BITS", 1},
    };
    for (size_t i = 0; i < sizeof ints / sizeof ints[0]; i++) {
        GLint v[2] = {0, 0};
        glGetIntegerv(ints[i].e, v);
        if (ints[i].count == 2)
            mvmz_log("  %s = %d x %d", ints[i].n, v[0], v[1]);
        else
            mvmz_log("  %s = %d", ints[i].n, v[0]);
    }
    GLint range[2] = {0, 0}, prec = 0;
    glGetShaderPrecisionFormat(GL_FRAGMENT_SHADER, GL_HIGH_FLOAT, range, &prec);
    mvmz_log("  fragment highp float: range %d..%d precision %d", range[0], range[1], prec);
    while (glGetError() != GL_NO_ERROR) {
    }
}

// ------------------------------------------------------------------ shader compile check
static uint64_t fnv1a(const char *a, const char *b)
{
    uint64_t h = 1469598103934665603ull;
    for (const char *p = a; *p; p++)
        h = (h ^ (uint8_t)*p) * 1099511628211ull;
    h = (h ^ 0xff) * 1099511628211ull;
    for (const char *p = b; *p; p++)
        h = (h ^ (uint8_t)*p) * 1099511628211ull;
    return h;
}

static uint64_t g_seen[512];
static int g_nseen;
int glprobe_programs_ok, glprobe_programs_failed;

static GLuint compile(GLenum type, const char *src, char *log, size_t logsz)
{
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        glGetShaderInfoLog(s, (GLsizei)logsz, NULL, log);
        glDeleteShader(s);
        return 0;
    }
    return s;
}

static void log_source(const char *what, const char *src)
{
    // numbered lines, so compiler errors can be matched up
    int line = 1;
    const char *p = src;
    while (*p) {
        size_t n = strcspn(p, "\n");
        mvmz_log("    %s %3d| %.*s", what, line++, (int)(n > 200 ? 200 : n), p);
        p += n;
        if (*p == '\n')
            p++;
    }
}

int glprobe_check_program(const char *vs, const char *fs)
{
    uint64_t h = fnv1a(vs, fs);
    for (int i = 0; i < g_nseen; i++)
        if (g_seen[i] == h)
            return 1;
    if (g_nseen < (int)(sizeof g_seen / sizeof g_seen[0]))
        g_seen[g_nseen++] = h;
    char log[1024] = "";
    // as the WebGL binding hands them to the GL (PIXI uses `sample`, reserved in later GLSL)
    char *vs_fixed = mvmz_webgl_fix_glsl(vs, strlen(vs)), *fs_fixed = mvmz_webgl_fix_glsl(fs, strlen(fs));
    if (vs_fixed)
        vs = vs_fixed;
    if (fs_fixed)
        fs = fs_fixed;
    double t0 = mvmz_mono_ms();
    GLuint v = compile(GL_VERTEX_SHADER, vs, log, sizeof log);
    GLuint f = v ? compile(GL_FRAGMENT_SHADER, fs, log, sizeof log) : 0;
    GLint linked = 0;
    GLuint prog = 0;
    if (v && f) {
        prog = glCreateProgram();
        glAttachShader(prog, v);
        glAttachShader(prog, f);
        glLinkProgram(prog);
        glGetProgramiv(prog, GL_LINK_STATUS, &linked);
        if (!linked)
            glGetProgramInfoLog(prog, sizeof log, NULL, log);
    }
    double ms = mvmz_mono_ms() - t0;
    int ok = v && f && linked;
    mvmz_log("SHADER #%d %s in %.1f ms (vs %zu + fs %zu bytes)%s%s", g_nseen, ok ? "ok" : "FAILED", ms, strlen(vs),
             strlen(fs), ok ? "" : ": ", ok ? "" : log);
    if (!ok) {
        log_source("vs", vs);
        log_source("fs", fs);
    }
    if (prog)
        glDeleteProgram(prog);
    if (v)
        glDeleteShader(v);
    if (f)
        glDeleteShader(f);
    free(vs_fixed);
    free(fs_fixed);
    if (ok)
        glprobe_programs_ok++;
    else
        glprobe_programs_failed++;
    return ok;
}

// ------------------------------------------------------------------ microbenchmarks
static const char *const VS =
    "attribute vec2 aPos; attribute vec2 aUv; attribute vec4 aColor;\n"
    "uniform mat3 uProj; varying vec2 vUv; varying vec4 vColor;\n"
    "void main() { gl_Position = vec4((uProj * vec3(aPos, 1.0)).xy, 0.0, 1.0); vUv = aUv; vColor = aColor; }\n";
static const char *const FS =
    "precision mediump float; varying vec2 vUv; varying vec4 vColor; uniform sampler2D uTex;\n"
    "void main() { gl_FragColor = texture2D(uTex, vUv) * vColor; }\n";

static void bench_upload(void)
{
    const int W = 1024, H = 1024;
    uint8_t *px = malloc((size_t)W * H * 4);
    for (int i = 0; i < W * H * 4; i++)
        px[i] = (uint8_t)(i * 7);
    GLuint tex;
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, W, H, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glFinish();
    // full 4 MB uploads, waited for
    double t0 = mvmz_mono_ms();
    const int N = 20;
    for (int i = 0; i < N; i++) {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, px);
        glFinish();
    }
    double ms = (mvmz_mono_ms() - t0) / N;
    mvmz_log("BENCH upload 1024x1024 RGBA texSubImage2D+finish: %.2f ms each, %.0f MB/s", ms, 4.0 / (ms / 1000.0));
    // a menu opening: ~1.4 Mpx in window-sized pieces (816x624 ≈ 0.5 Mpx), no finish in between
    t0 = mvmz_mono_ms();
    for (int i = 0; i < 3; i++)
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 816, 624, GL_RGBA, GL_UNSIGNED_BYTE, px);
    double submit = mvmz_mono_ms() - t0;
    glFinish();
    mvmz_log("BENCH upload 3 x 816x624 (1.5 Mpx): submit %.2f ms, done %.2f ms", submit, mvmz_mono_ms() - t0);
    // many small uploads (text glyph runs, window contents): 200 x 64x32
    t0 = mvmz_mono_ms();
    for (int i = 0; i < 200; i++)
        glTexSubImage2D(GL_TEXTURE_2D, 0, (i % 16) * 64, (i / 16) * 32, 64, 32, GL_RGBA, GL_UNSIGNED_BYTE, px);
    submit = mvmz_mono_ms() - t0;
    glFinish();
    mvmz_log("BENCH upload 200 x 64x32: submit %.2f ms, done %.2f ms", submit, mvmz_mono_ms() - t0);
    // re-specifying with texImage2D (the "texture versioning" alternative to waiting)
    t0 = mvmz_mono_ms();
    for (int i = 0; i < 10; i++)
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 816, 624, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    submit = mvmz_mono_ms() - t0;
    glFinish();
    mvmz_log("BENCH texImage2D 10 x 816x624: submit %.2f ms, done %.2f ms", submit, mvmz_mono_ms() - t0);
    glDeleteTextures(1, &tex);
    free(px);
}

// PIXI-like batches: interleaved vertices (x, y, u, v, rgba8) = 20 bytes, 4 per quad, an index
// buffer, the vertex data re-uploaded with bufferSubData before every draw.
static void bench_draw(int width, int height, int vsync_frames)
{
    char log[512];
    GLuint v = compile(GL_VERTEX_SHADER, VS, log, sizeof log);
    GLuint f = v ? compile(GL_FRAGMENT_SHADER, FS, log, sizeof log) : 0;
    if (!v || !f) {
        mvmz_log("BENCH draw: shader failed: %s", log);
        return;
    }
    GLuint prog = glCreateProgram();
    glAttachShader(prog, v);
    glAttachShader(prog, f);
    glBindAttribLocation(prog, 0, "aPos");
    glBindAttribLocation(prog, 1, "aUv");
    glBindAttribLocation(prog, 2, "aColor");
    glLinkProgram(prog);
    glUseProgram(prog);
    const float proj[9] = {2.0f / width, 0, 0, 0, -2.0f / height, 0, -1, 1, 1};
    glUniformMatrix3fv(glGetUniformLocation(prog, "uProj"), 1, GL_FALSE, proj);
    glUniform1i(glGetUniformLocation(prog, "uTex"), 0);

    enum { QUADS = 2000 };
    typedef struct {
        float x, y, u, v;
        uint32_t c;
    } Vtx;
    Vtx *vtx = malloc(sizeof(Vtx) * 4 * QUADS);
    uint16_t *idx = malloc(sizeof(uint16_t) * 6 * QUADS);
    for (int q = 0; q < QUADS; q++) {
        uint16_t b = (uint16_t)(q * 4);
        uint16_t i6[6] = {b, (uint16_t)(b + 1), (uint16_t)(b + 2), b, (uint16_t)(b + 2), (uint16_t)(b + 3)};
        memcpy(idx + q * 6, i6, sizeof i6);
    }
    GLuint buf[2], tex;
    glGenBuffers(2, buf);
    glBindBuffer(GL_ARRAY_BUFFER, buf[0]);
    glBufferData(GL_ARRAY_BUFFER, sizeof(Vtx) * 4 * QUADS, NULL, GL_DYNAMIC_DRAW);
    glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, buf[1]);
    glBufferData(GL_ELEMENT_ARRAY_BUFFER, sizeof(uint16_t) * 6 * QUADS, idx, GL_STATIC_DRAW);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void *)0);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void *)8);
    glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Vtx), (void *)16);
    for (int i = 0; i < 3; i++)
        glEnableVertexAttribArray((GLuint)i);
    uint32_t *px = malloc(256 * 256 * 4);
    for (int i = 0; i < 256 * 256; i++)
        px[i] = 0xff000000u | (uint32_t)(i * 2654435761u >> 8);
    glGenTextures(1, &tex);
    glBindTexture(GL_TEXTURE_2D, tex);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 256, 256, 0, GL_RGBA, GL_UNSIGNED_BYTE, px);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    glViewport(0, 0, width, height);

    // Buffer update strategies (first PS4 run: small glBufferSubData into a buffer the previous
    // draw still uses stalls ~3.4 ms on Piglet, large ones don't):
    //   0 = glBufferSubData into the same buffer every batch
    //   1 = glBufferData (new storage) every batch
    //   2 = ring of RING buffers, glBufferSubData into the next one
    //   3 = one big buffer, each batch of the frame at its own offset
    static const char *const mode_name[] = {"subdata same", "bufferData", "ring", "offsets"};
    enum { RING = 256 };
    GLuint ring[RING], big;
    glGenBuffers(RING, ring);
    for (int i = 0; i < RING; i++) {
        glBindBuffer(GL_ARRAY_BUFFER, ring[i]);
        glBufferData(GL_ARRAY_BUFFER, sizeof(Vtx) * 4 * QUADS, NULL, GL_DYNAMIC_DRAW);
    }
    glGenBuffers(1, &big);
    glBindBuffer(GL_ARRAY_BUFFER, big);
    glBufferData(GL_ARRAY_BUFFER, sizeof(Vtx) * 4 * 200 * 30, NULL, GL_DYNAMIC_DRAW);
    int ring_pos = 0;
    // (batches per frame, quads per batch, mode): MV map ≈ 7 draws, MZ menus ≈ 60, a busy scene more
    static const int cases[][3] = {{0, 0, 0},   {8, 250, 0}, {60, 30, 0}, {60, 30, 1}, {60, 30, 2}, {60, 30, 3},
                                   {200, 10, 0}, {200, 10, 1}, {200, 10, 2}, {200, 10, 3}, {20, 2000, 0}};
    for (size_t c = 0; c < sizeof cases / sizeof cases[0]; c++) {
        int batches = cases[c][0], per = cases[c][1], mode = cases[c][2];
        double submit_sum = 0, frame_sum = 0;
        // the stalling cases take up to ~0.7 s a frame: fewer frames for them
        int frames = batches >= 60 && mode == 0 ? 20 : vsync_frames;
        for (int fr = 0; fr < frames; fr++) {
            double t0 = mvmz_mono_ms();
            glClearColor(0.1f, 0.1f, 0.2f, 1);
            glClear(GL_COLOR_BUFFER_BIT);
            for (int b = 0; b < batches; b++) {
                for (int q = 0; q < per; q++) {
                    float x = (float)((q * 37 + b * 91 + fr * 3) % (width - 48)), y = (float)((q * 53 + b * 17) % (height - 48));
                    Vtx *o = vtx + q * 4;
                    o[0] = (Vtx){x, y, 0, 0, 0xffffffffu};
                    o[1] = (Vtx){x + 48, y, 1, 0, 0xffffffffu};
                    o[2] = (Vtx){x + 48, y + 48, 1, 1, 0xffffffffu};
                    o[3] = (Vtx){x, y + 48, 0, 1, 0xffffffffu};
                }
                GLsizeiptr bytes = (GLsizeiptr)(sizeof(Vtx) * 4 * per);
                size_t base = 0;
                switch (mode) {
                case 0:
                    glBufferSubData(GL_ARRAY_BUFFER, 0, bytes, vtx);
                    break;
                case 1:
                    glBufferData(GL_ARRAY_BUFFER, bytes, vtx, GL_STREAM_DRAW);
                    break;
                case 2:
                    glBindBuffer(GL_ARRAY_BUFFER, ring[ring_pos++ % RING]);
                    glBufferSubData(GL_ARRAY_BUFFER, 0, bytes, vtx);
                    break;
                case 3:
                    glBindBuffer(GL_ARRAY_BUFFER, big);
                    base = (size_t)b * (size_t)bytes;
                    glBufferSubData(GL_ARRAY_BUFFER, (GLintptr)base, bytes, vtx);
                    break;
                }
                if (mode >= 2) {
                    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void *)(base + 0));
                    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void *)(base + 8));
                    glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Vtx), (void *)(base + 16));
                }
                glDrawElements(GL_TRIANGLES, 6 * per, GL_UNSIGNED_SHORT, 0);
            }
            double t1 = mvmz_mono_ms();
            mvmz_gl_present();
            double t2 = mvmz_mono_ms();
            submit_sum += t1 - t0;
            frame_sum += t2 - t0;
        }
        glFinish();
        // back to the shared buffer for the next case
        glBindBuffer(GL_ARRAY_BUFFER, buf[0]);
        glBufferData(GL_ARRAY_BUFFER, sizeof(Vtx) * 4 * QUADS, NULL, GL_DYNAMIC_DRAW);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void *)0);
        glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(Vtx), (void *)8);
        glVertexAttribPointer(2, 4, GL_UNSIGNED_BYTE, GL_TRUE, sizeof(Vtx), (void *)16);
        mvmz_log("BENCH draw %3d batches x %4d quads (48x48 px), %-12s: submit %.2f ms/frame, with present %.2f ms/frame (%d frames)",
                 batches, per, mode_name[mode], submit_sum / frames, frame_sum / frames, frames);
    }
    glDeleteBuffers(RING, ring);
    glDeleteBuffers(1, &big);
    glDeleteTextures(1, &tex);
    glDeleteBuffers(2, buf);
    glDeleteProgram(prog);
    glDeleteShader(v);
    glDeleteShader(f);
    free(vtx);
    free(idx);
    free(px);
}

void glprobe_bench(int width, int height)
{
    bench_upload();
    bench_draw(width, height, 120);
    while (glGetError() != GL_NO_ERROR) {
    }
}

// ------------------------------------------------------------------ uniform arrays (PS4 run 3)
// MV (PIXI 4) broke on Shacc in run 2 while MZ (PIXI 5) did not: a filter uniform missing from the
// active list, a black title, sprites with the wrong pixels. This draws with a sampler array and a
// float array, set through the plain name (as PIXI does) and through "name[0]", and reads the
// pixels back, so the PS4 log says exactly what Shacc does with array uniforms.
static const char *k_ua_vs =
    "attribute vec2 aPos; attribute float aId; varying float vId;\n"
    "void main(void){ vId = aId; gl_Position = vec4(aPos, 0.0, 1.0); }\n";
static const char *k_ua_fs =
    "precision mediump float;\n"
    "varying float vId;\n"
    "uniform sampler2D uSamplers[4];\n"
    "uniform float m[4];\n"
    "uniform float uAlpha;\n"
    "void main(void){\n"
    "  vec4 c; float id = floor(vId + 0.5);\n"
    "  if (id == 0.0) c = texture2D(uSamplers[0], vec2(0.5));\n"
    "  else if (id == 1.0) c = texture2D(uSamplers[1], vec2(0.5));\n"
    "  else if (id == 2.0) c = texture2D(uSamplers[2], vec2(0.5));\n"
    "  else c = texture2D(uSamplers[3], vec2(0.5));\n"
    "  gl_FragColor = vec4(c.rgb * m[int(id)], uAlpha);\n"
    "}\n";

static void ua_list(GLuint p)
{
    GLint n = 0;
    glGetProgramiv(p, GL_ACTIVE_UNIFORMS, &n);
    char line[1024];
    size_t l = (size_t)snprintf(line, sizeof line, "GLPROBE uniforms: %d active:", n);
    for (GLint i = 0; i < n && l < sizeof line - 80; i++) {
        char name[128] = "";
        GLint size = 0;
        GLenum type = 0;
        GLsizei len = 0;
        glGetActiveUniform(p, (GLuint)i, sizeof name, &len, &size, &type, name);
        l += (size_t)snprintf(line + l, sizeof line - l, " %s(size %d, 0x%x, loc %d)", name, size, type,
                              glGetUniformLocation(p, name));
    }
    mvmz_log("%s", line);
    const char *names[] = {"uSamplers", "uSamplers[0]", "uSamplers[1]", "m", "m[0]", "m[3]", "uAlpha"};
    l = (size_t)snprintf(line, sizeof line, "GLPROBE locations:");
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++)
        l += (size_t)snprintf(line + l, sizeof line - l, " %s=%d", names[i], glGetUniformLocation(p, names[i]));
    mvmz_log("%s", line);
}

void glprobe_uniform_arrays(void)
{
    char log[1024] = "";
    GLuint v = compile(GL_VERTEX_SHADER, k_ua_vs, log, sizeof log);
    GLuint f = v ? compile(GL_FRAGMENT_SHADER, k_ua_fs, log, sizeof log) : 0;
    if (!v || !f) {
        mvmz_log("GLPROBE uniform arrays: compile failed: %s", log);
        return;
    }
    GLuint p = glCreateProgram();
    glAttachShader(p, v);
    glAttachShader(p, f);
    glBindAttribLocation(p, 0, "aPos");
    glBindAttribLocation(p, 1, "aId");
    glLinkProgram(p);
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    if (!ok) {
        glGetProgramInfoLog(p, sizeof log, NULL, log);
        mvmz_log("GLPROBE uniform arrays: link failed: %s", log);
        return;
    }
    ua_list(p);
    // four 1x1 textures: red, green, blue, white
    static const uint8_t px[4][4] = {{255, 0, 0, 255}, {0, 255, 0, 255}, {0, 0, 255, 255}, {255, 255, 255, 255}};
    GLuint tex[4];
    glGenTextures(4, tex);
    for (int i = 0; i < 4; i++) {
        glActiveTexture(GL_TEXTURE0 + i);
        glBindTexture(GL_TEXTURE_2D, tex[i]);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, px[i]);
    }
    // 4 columns of a 4x1 target, one per texture id
    GLuint fbo, ctex;
    glGenTextures(1, &ctex);
    glActiveTexture(GL_TEXTURE0 + 4);
    glBindTexture(GL_TEXTURE_2D, ctex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 4, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, ctex, 0);
    float vtx[4 * 6 * 3];
    int k = 0;
    for (int i = 0; i < 4; i++) {
        float x0 = -1 + i * 0.5f, x1 = x0 + 0.5f;
        float q[6][2] = {{x0, -1}, {x1, -1}, {x1, 1}, {x0, -1}, {x1, 1}, {x0, 1}};
        for (int j = 0; j < 6; j++) {
            vtx[k++] = q[j][0];
            vtx[k++] = q[j][1];
            vtx[k++] = (float)i;
        }
    }
    GLuint vb;
    glGenBuffers(1, &vb);
    glBindBuffer(GL_ARRAY_BUFFER, vb);
    glBufferData(GL_ARRAY_BUFFER, sizeof vtx, vtx, GL_STATIC_DRAW);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 12, (void *)0);
    glVertexAttribPointer(1, 1, GL_FLOAT, GL_FALSE, 12, (void *)8);
    glViewport(0, 0, 4, 1);
    glDisable(GL_BLEND);
    glDisable(GL_SCISSOR_TEST);
    glUseProgram(p);
    static const GLint units[4] = {0, 1, 2, 3};
    static const GLfloat mul[4] = {1, 1, 1, 1};
    for (int way = 0; way < 2; way++) {
        const char *s_name = way ? "uSamplers[0]" : "uSamplers", *m_name = way ? "m[0]" : "m";
        while (glGetError() != GL_NO_ERROR) {
        }
        glUniform1iv(glGetUniformLocation(p, s_name), 4, units);
        GLenum e1 = glGetError();
        glUniform1fv(glGetUniformLocation(p, m_name), 4, mul);
        GLenum e2 = glGetError();
        glUniform1f(glGetUniformLocation(p, "uAlpha"), 1.0f);
        glClearColor(0, 0, 0, 0);
        glClear(GL_COLOR_BUFFER_BIT);
        glDrawArrays(GL_TRIANGLES, 0, 24);
        uint8_t out[16];
        glReadPixels(0, 0, 4, 1, GL_RGBA, GL_UNSIGNED_BYTE, out);
        int good = !memcmp(out, px, 16);
        mvmz_log("GLPROBE uniform arrays via %s/%s: errors 0x%x 0x%x, pixels %02x%02x%02x%02x %02x%02x%02x%02x "
                 "%02x%02x%02x%02x %02x%02x%02x%02x -> %s",
                 s_name, m_name, e1, e2, out[0], out[1], out[2], out[3], out[4], out[5], out[6], out[7], out[8], out[9],
                 out[10], out[11], out[12], out[13], out[14], out[15],
                 good ? "OK" : "WRONG (want ff0000ff 00ff00ff 0000ffff ffffffff)");
    }
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &ctex);
    glDeleteTextures(4, tex);
    glDeleteBuffers(1, &vb);
    glDeleteProgram(p);
    glDeleteShader(v);
    glDeleteShader(f);
    glActiveTexture(GL_TEXTURE0);
    glDisableVertexAttribArray(1);
}
