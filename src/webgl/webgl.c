// WebGL 1 on OpenGL ES 2.0 for QuickJS. See webgl.h.
//
// Measured use (docs/API-INVENTORY.md): ~80 WebGL 1 entry points, uploads always RGBA /
// UNSIGNED_BYTE from images or canvases with UNPACK_PREMULTIPLY_ALPHA_WEBGL, flip-Y never set.
// WebGL objects are JS objects holding a GL name; the bindings WebGL lets scripts read back
// (getParameter of *_BINDING, CURRENT_PROGRAM) come from a shadow kept here.
//
// Element sources for texImage2D/texSubImage2D (image, canvas, ImageData, video) are read through
// a small protocol, so the DOM layer can be JS (spike) or native (later):
//   source.__rgba  ArrayBuffer, tightly packed RGBA, source.__w x source.__h pixels
//   source.__premul  true if __rgba is premultiplied already (canvas backing stores)
//   else source.data (ImageData: Uint8ClampedArray, straight alpha) with width/height
//   else transparent black of the source's size (a canvas or video without pixels yet).
#include "webgl/webgl.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef MVMZ_JS_JSC
#include <pthread.h>
#endif

#include "gl/gl.h"
#include "gl/glctx.h"
#include "host/clock.h"
#include "host/log.h"

#define WEBGL_UNPACK_FLIP_Y 0x9240
#define WEBGL_UNPACK_PREMULTIPLY_ALPHA 0x9241
#define WEBGL_CONTEXT_LOST 0x9242
#define WEBGL_UNPACK_COLORSPACE_CONVERSION 0x9243
#define WEBGL_BROWSER_DEFAULT 0x9244
#define WEBGL_DEPTH_STENCIL 0x84F9
#define WEBGL_DEPTH_STENCIL_ATTACHMENT 0x821A
#define MAX_UNITS 32

MvmzWebglStats mvmz_webgl_stats;

// ------------------------------------------------------------------ classes
enum { K_BUFFER, K_TEXTURE, K_FRAMEBUFFER, K_RENDERBUFFER, K_SHADER, K_PROGRAM, K_VAO, K_COUNT };
static const char *const k_class_names[K_COUNT] = {"WebGLBuffer",  "WebGLTexture", "WebGLFramebuffer",
                                                   "WebGLRenderbuffer", "WebGLShader",  "WebGLProgram",
                                                   "WebGLVertexArrayObjectOES"};
static mjs_class_id k_class_id[K_COUNT];
static mjs_class_id g_ctx_class, g_loc_class, g_info_class, g_prec_class;

typedef struct {
    char name[128];   // as scripts see it (WebGL form: arrays end in "[0]")
    GLint size;
    GLenum type;
} UniInfo;

typedef struct {
    GLuint name;
    int kind;
    int deleted;
    // K_BUFFER: copy of the contents (ARRAY/ELEMENT buffers), see bufferSubData
    uint8_t *shadow;
    size_t size;
    GLenum usage;
    uint64_t upload_serial;   // g_draw_serial when the GL storage was last written
    // K_PROGRAM: active uniforms as reported to scripts (built at link, see build_uniforms)
    UniInfo *uni;
    int nuni;
    // K_TEXTURE: bytes of its level-0 2D storage (counted in mvmz_webgl_stats.tex_live)
    size_t tex_bytes;
} GlObj;

typedef struct {
    GLint loc;
} GlLoc;

#define MAX_CANVAS_BUFFERS 3
typedef struct WglCtx {
    mjs_ref canvas;
    mjs_ref ext[8];            // getExtension results, by index into k_ext
    int lost;
    int premul, flip_y, colorspace;
    int attr_alpha, attr_depth, attr_stencil, attr_antialias, attr_premul, attr_preserve, attr_fail_caveat;
    // default framebuffer (an FBO of the canvas size). Without preserveDrawingBuffer it is a ring
    // of colour textures (one FBO each, sharing the depth/stencil renderbuffer): the frame draws
    // into one while the screen blit of the previous frame still reads another, so drawing never
    // waits for the flip. fbo/color_tex are the ones drawn into now; shown_i is the last finished.
    GLuint fbo, color_tex, rb_depth_stencil, rb_depth, rb_stencil;
    GLuint ring_fbo[MAX_CANVAS_BUFFERS], ring_tex[MAX_CANVAS_BUFFERS];
    int nring, draw_i, shown_i, drawn;
    int fb_w, fb_h;
    // shadow of the bindings scripts can read back; MJS_NULL = none / default
    mjs_ref fb, array_buf, elem_buf, rb, program, vao;
    mjs_ref tex2d[MAX_UNITS], cube[MAX_UNITS];
    int unit;
    GLenum error;   // an error WebGL generates itself (a buffer too small), reported first by getError
} WglCtx;

static WglCtx *g_cur;      // context whose state is in the GL right now
static WglCtx *g_main;     // last context that drew into its default framebuffer
static int g_has_packed_ds, g_has_vao, g_has_uint, g_has_deriv, g_has_minmax;
static PFNGLGENVERTEXARRAYSOESPROC p_glGenVertexArraysOES;
static PFNGLDELETEVERTEXARRAYSOESPROC p_glDeleteVertexArraysOES;
static PFNGLBINDVERTEXARRAYOESPROC p_glBindVertexArrayOES;
static uint8_t *g_scratch;
static size_t g_scratch_cap;
static uint64_t g_draw_serial;   // counts draw calls
static int g_bufsub_plain;       // MVMZ_BUFSUB=plain: bufferSubData always as is (for comparison)
static int g_gl_debug;           // MVMZ_GL_DEBUG=1: log GL errors after uniform calls and draws
static int g_canvas_buffers = MAX_CANVAS_BUFFERS;   // MVMZ_CANVAS_BUFFERS=n (1 = a single buffer)
static double g_gl_trace_ms;     // MVMZ_GL_TRACE=ms: wrap every method; log calls slower than ms
                                 // and every GL error with the method that raised it
static double g_upload_log_kb;   // MVMZ_UPLOAD_LOG=KB: log texture uploads from elements of at least KB
static int g_gl_time;            // MVMZ_GL_TIME=1: wrap every method; add up the time spent in them
static double g_gl_time_ms;
static unsigned long g_gl_time_calls;
static int g_trace_slow_logged, g_trace_err_logged;
static int g_gl_errors_logged;

static void gl_check(const char *what)
{
    if (!g_gl_debug)
        return;
    GLenum e = glGetError();
    if (e != GL_NO_ERROR && g_gl_errors_logged < 40) {
        g_gl_errors_logged++;
        mvmz_log("webgl: GL error 0x%04x after %s", e, what);
    }
}

static void *scratch(size_t n)
{
    if (n > g_scratch_cap) {
        free(g_scratch);
        g_scratch_cap = n + n / 4;
        g_scratch = malloc(g_scratch_cap);
        if (!g_scratch)
            g_scratch_cap = 0;
    }
    return g_scratch;
}

// ---- live texture storage (STATS, and the runtime's texture budget)
static void (*g_oom_handler)(void);
static GLenum g_pending_error;   // an error other than OUT_OF_MEMORY seen by the upload check

void mvmz_webgl_set_oom_handler(void (*fn)(void))
{
    g_oom_handler = fn;
}

static void tex_forget(GlObj *o)
{
    if (o->tex_bytes) {
        mvmz_webgl_stats.tex_live -= o->tex_bytes;
        mvmz_webgl_stats.tex_live_n--;
        o->tex_bytes = 0;
    }
}

static void gl_delete(int kind, GLuint n)
{
    switch (kind) {
    case K_BUFFER: glDeleteBuffers(1, &n); break;
    case K_TEXTURE: glDeleteTextures(1, &n); break;
    case K_FRAMEBUFFER: glDeleteFramebuffers(1, &n); break;
    case K_RENDERBUFFER: glDeleteRenderbuffers(1, &n); break;
    case K_SHADER: glDeleteShader(n); break;
    case K_PROGRAM: glDeleteProgram(n); break;
    case K_VAO: if (p_glDeleteVertexArraysOES) p_glDeleteVertexArraysOES(1, &n); break;
    }
}

#ifdef MVMZ_JS_JSC
// JSC runs finalizers when it sweeps, which need not be inside a WebGL call or on the GL thread:
// the GL objects of collected WebGL objects are deleted at the next WebGL call (dead_flush).
static pthread_mutex_t g_dead_lock = PTHREAD_MUTEX_INITIALIZER;
static struct {
    int kind;
    GLuint name;
} *g_dead;
static int g_ndead, g_dead_cap;
static volatile int g_dead_any;

static void dead_add(int kind, GLuint n)
{
    pthread_mutex_lock(&g_dead_lock);
    if (g_ndead == g_dead_cap) {
        int cap = g_dead_cap ? g_dead_cap * 2 : 256;
        void *p = realloc(g_dead, (size_t)cap * sizeof *g_dead);
        if (p) {
            g_dead = p;
            g_dead_cap = cap;
        }
    }
    if (g_ndead < g_dead_cap) {
        g_dead[g_ndead].kind = kind;
        g_dead[g_ndead].name = n;
        g_ndead++;
    }
    g_dead_any = 1;
    pthread_mutex_unlock(&g_dead_lock);
}

static void dead_flush(void)
{
    if (!g_dead_any)
        return;
    pthread_mutex_lock(&g_dead_lock);
    for (int i = 0; i < g_ndead; i++)
        gl_delete(g_dead[i].kind, g_dead[i].name);
    g_ndead = 0;
    g_dead_any = 0;
    pthread_mutex_unlock(&g_dead_lock);
}
#else
#define dead_add(kind, n) gl_delete(kind, n)
#define dead_flush() ((void)0)
#endif

void mvmz_webgl_release_dead(void)
{
    dead_flush();
}

static void obj_finalizer(mjs_rt *rt, void *opaque)
{
    (void)rt;
    GlObj *o = opaque;
    if (!o)
        return;
    if (!o->deleted && o->name) {
        dead_add(o->kind, o->name);
        if (o->kind == K_TEXTURE)
            tex_forget(o);
    }
    free(o->shadow);
    free(o->uni);
    free(o);
}

static void plain_finalizer(mjs_rt *rt, void *opaque)
{
    (void)rt;
    free(opaque);
}

static void ctx_free_gl(WglCtx *c)
{
    for (int i = 0; i < c->nring; i++) {
        glDeleteFramebuffers(1, &c->ring_fbo[i]);
        glDeleteTextures(1, &c->ring_tex[i]);
        c->ring_fbo[i] = c->ring_tex[i] = 0;
    }
    c->nring = c->draw_i = c->shown_i = c->drawn = 0;
    GLuint rbs[3] = {c->rb_depth_stencil, c->rb_depth, c->rb_stencil};
    for (int i = 0; i < 3; i++)
        if (rbs[i])
            glDeleteRenderbuffers(1, &rbs[i]);
    c->fbo = c->color_tex = c->rb_depth_stencil = c->rb_depth = c->rb_stencil = 0;
    c->fb_w = c->fb_h = 0;
}

#define CTX_VALUES(X)            \
    X(canvas) X(fb) X(array_buf) \
    X(elem_buf) X(rb) X(program) X(vao)

static void ctx_finalizer(mjs_rt *rt, void *opaque)
{
    WglCtx *c = opaque;
    if (!c)
        return;
#define FREEV(f) mjs_ref_free_rt(rt, &c->f);
    CTX_VALUES(FREEV)
#undef FREEV
    for (int i = 0; i < 8; i++)
        mjs_ref_free_rt(rt, &c->ext[i]);
    for (int i = 0; i < MAX_UNITS; i++) {
        mjs_ref_free_rt(rt, &c->tex2d[i]);
        mjs_ref_free_rt(rt, &c->cube[i]);
    }
    ctx_free_gl(c);
    if (g_cur == c)
        g_cur = NULL;
    if (g_main == c)
        g_main = NULL;
    free(c);
}

static void ctx_mark(mjs_rt *rt, void *opaque, mjs_mark_func *mark)
{
    WglCtx *c = opaque;
    if (!c)
        return;
#define MARKV(f) mjs_ref_mark(rt, &c->f, mark);
    CTX_VALUES(MARKV)
#undef MARKV
    for (int i = 0; i < 8; i++)
        mjs_ref_mark(rt, &c->ext[i], mark);
    for (int i = 0; i < MAX_UNITS; i++) {
        mjs_ref_mark(rt, &c->tex2d[i], mark);
        mjs_ref_mark(rt, &c->cube[i], mark);
    }
}

// owner: the context's JS object, whose class marks the slots (on JSC, a slot without an owner
// would keep its value, and through it the context and its canvas, alive for good)
static void set_shadow(mjs_ctx *ctx, mjs_val owner, mjs_ref *slot, mjs_val v)
{
    mjs_ref_set(ctx, owner, slot, v);
}

// ------------------------------------------------------------------ argument helpers
// WebGL converts arguments with WebIDL rules; numbers are by far the common case.
static inline int32_t I(mjs_ctx *ctx, mjs_val v)
{
    return mjs_arg_int32(ctx, v);
}
static inline uint32_t U(mjs_ctx *ctx, mjs_val v)
{
    return (uint32_t)I(ctx, v);
}
static inline double F(mjs_ctx *ctx, mjs_val v)
{
    return mjs_arg_float64(ctx, v);
}
static inline int B(mjs_ctx *ctx, mjs_val v)
{
    return mjs_to_bool(ctx, v) > 0;
}

// Bytes of an ArrayBuffer or ArrayBufferView. 0 = ok.
static int get_bytes(mjs_ctx *ctx, mjs_val v, uint8_t **p, size_t *len)
{
    return mjs_get_bytes(ctx, v, p, len);
}

// GL name of a WebGL object argument of class `kind`; null/undefined -> 0. -1 = wrong type.
static int obj_arg(mjs_ctx *ctx, mjs_val v, int kind, GLuint *out)
{
    if (mjs_is_null(v) || mjs_is_undefined(v)) {
        *out = 0;
        return 0;
    }
    GlObj *o = mjs_get_opaque(v, k_class_id[kind]);
    if (!o)
        return -1;
    *out = o->deleted ? 0 : o->name;
    return 0;
}

static mjs_val new_obj(mjs_ctx *ctx, int kind, GLuint name)
{
    GlObj *o = calloc(1, sizeof *o);
    if (!o)
        return mjs_throw_out_of_memory(ctx);
    o->name = name;
    o->kind = kind;
    mjs_val v = mjs_new_object_class(ctx, k_class_id[kind], o);
    if (mjs_is_exception(v))
        free(o);
    return v;
}

// ------------------------------------------------------------------ GL errors of our own GL work
// The default framebuffer set-up and present run outside the game's calls, so an error they cause
// would be blamed on the game's next call (runs H and I: 0x0501 / 0x0502 "after isContextLost()",
// PS4 only). They check each step: the set-up always (it runs on canvas resizes only), present in
// its first frames (g_present_checks) or with MVMZ_GL_DEBUG.
static int g_present_checks;
static int g_own_errors_logged;

static void own_gl_check(const char *what, int w, int h)
{
    GLenum e;
    while ((e = glGetError()) != GL_NO_ERROR)
        if (g_own_errors_logged < 20) {
            g_own_errors_logged++;
            mvmz_log("webgl: GL error 0x%04x in %s (%dx%d)", e, what, w, h);
        }
}

// ------------------------------------------------------------------ default framebuffer
static void canvas_size(mjs_ctx *ctx, WglCtx *c, int *w, int *h)
{
    mjs_val vw = mjs_get_property_str(ctx, c->canvas, "width");
    mjs_val vh = mjs_get_property_str(ctx, c->canvas, "height");
    *w = I(ctx, vw);
    *h = I(ctx, vh);
    mjs_free(ctx, vw);
    mjs_free(ctx, vh);
    if (*w < 1)
        *w = 1;
    if (*h < 1)
        *h = 1;
}

static void ensure_default_fb(mjs_ctx *ctx, WglCtx *c)
{
    int w, h;
    canvas_size(ctx, c, &w, &h);
    if (c->fbo && w == c->fb_w && h == c->fb_h)
        return;
    GLint prev_tex = 0, prev_rb = 0, prev_fb = 0;
    own_gl_check("the call before a default framebuffer set-up", w, h);   // not ours: logged apart
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &prev_tex);
    glGetIntegerv(GL_RENDERBUFFER_BINDING, &prev_rb);
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &prev_fb);
    ctx_free_gl(c);
    own_gl_check("default framebuffer: freeing the old one", w, h);
    c->fb_w = w;
    c->fb_h = h;
    // PIXI masks need a stencil buffer (it asks for stencil:true); depth is part of the default
    // context attributes.
    if (g_has_packed_ds) {
        glGenRenderbuffers(1, &c->rb_depth_stencil);
        glBindRenderbuffer(GL_RENDERBUFFER, c->rb_depth_stencil);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH24_STENCIL8_OES, w, h);
    } else {
        glGenRenderbuffers(1, &c->rb_stencil);
        glBindRenderbuffer(GL_RENDERBUFFER, c->rb_stencil);
        glRenderbufferStorage(GL_RENDERBUFFER, GL_STENCIL_INDEX8, w, h);
    }
    own_gl_check("default framebuffer: depth/stencil storage", w, h);
    c->nring = c->attr_preserve ? 1 : g_canvas_buffers;
    GLenum st = GL_FRAMEBUFFER_COMPLETE;
    for (int i = 0; i < c->nring; i++) {
        glGenTextures(1, &c->ring_tex[i]);
        glBindTexture(GL_TEXTURE_2D, c->ring_tex[i]);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        glGenFramebuffers(1, &c->ring_fbo[i]);
        glBindFramebuffer(GL_FRAMEBUFFER, c->ring_fbo[i]);
        own_gl_check("default framebuffer: colour texture", w, h);
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, c->ring_tex[i], 0);
        if (g_has_packed_ds) {
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, c->rb_depth_stencil);
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, c->rb_depth_stencil);
        } else {
            glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_STENCIL_ATTACHMENT, GL_RENDERBUFFER, c->rb_stencil);
        }
        GLenum sti = glCheckFramebufferStatus(GL_FRAMEBUFFER);
        if (sti != GL_FRAMEBUFFER_COMPLETE)
            st = sti;
        // the color buffer starts transparent black, as a new WebGL canvas does
        glDisable(GL_SCISSOR_TEST);
        glClearColor(0, 0, 0, 0);
        glClearStencil(0);
        glClear(GL_COLOR_BUFFER_BIT | GL_STENCIL_BUFFER_BIT | (g_has_packed_ds ? GL_DEPTH_BUFFER_BIT : 0));
        own_gl_check("default framebuffer: attachments and clear", w, h);
    }
    c->draw_i = c->shown_i = 0;
    c->drawn = 0;
    c->fbo = c->ring_fbo[0];
    c->color_tex = c->ring_tex[0];
    if (st != GL_FRAMEBUFFER_COMPLETE)
        mvmz_log("webgl: default framebuffer %dx%d incomplete (0x%x)", w, h, st);
    else
        mvmz_log("webgl: default framebuffer %dx%d (%s, %d colour buffer%s)", w, h,
                 g_has_packed_ds ? "depth24+stencil8" : "stencil8, no depth", c->nring, c->nring > 1 ? "s" : "");
    // put back what the script had (clear color/scissor are restored by the caller's next calls
    // in practice: PIXI sets both before every clear; keep it exact anyway)
    glBindTexture(GL_TEXTURE_2D, (GLuint)prev_tex);
    own_gl_check("default framebuffer: restoring the texture binding", w, h);
    glBindRenderbuffer(GL_RENDERBUFFER, (GLuint)prev_rb);
    own_gl_check("default framebuffer: restoring the renderbuffer binding", w, h);
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)prev_fb);
    own_gl_check("default framebuffer: restoring the framebuffer binding", w, h);
}

// Puts c's framebuffer binding into the GL (contexts share the one GL context).
static void bind_current_fb(mjs_ctx *ctx, WglCtx *c)
{
    if (mjs_is_null(c->fb)) {
        ensure_default_fb(ctx, c);
        glBindFramebuffer(GL_FRAMEBUFFER, c->fbo);
    } else {
        GLuint n = 0;
        obj_arg(ctx, c->fb, K_FRAMEBUFFER, &n);
        glBindFramebuffer(GL_FRAMEBUFFER, n);
    }
}

// time spent in the GL by the heavy calls (driver work, not binding overhead)
#define TIMED(call)                                              \
    do {                                                         \
        uint64_t t0_ = mvmz_mono_ns();                           \
        call;                                                    \
        mvmz_webgl_stats.heavy_ns += mvmz_mono_ns() - t0_;       \
    } while (0)

static inline WglCtx *get_ctx(mjs_ctx *ctx, mjs_val this_val)
{
    WglCtx *c = mjs_get_opaque2(ctx, this_val, g_ctx_class);
    if (!c)
        return NULL;
    mvmz_webgl_stats.calls++;
    dead_flush();
    if (c != g_cur) {
        g_cur = c;
        bind_current_fb(ctx, c);
    }
    return c;
}

#define FN(name) static mjs_val wgl_##name(mjs_ctx *ctx, mjs_val this_val, int argc, mjs_val *argv)
#define CTX                                 \
    WglCtx *c = get_ctx(ctx, this_val);     \
    if (!c)                                 \
        return MJS_EXCEPTION;                \
    (void)c;
#define TYPE_ERR() mjs_throw_type_error(ctx, "WebGL: argument is not of the expected type")

// ------------------------------------------------------------------ simple state calls
#define SIMPLE1(name, call) FN(name) { CTX; call; return MJS_UNDEFINED; }
SIMPLE1(blendEquation, glBlendEquation(U(ctx, argv[0])))
SIMPLE1(clearDepth, glClearDepthf((GLfloat)F(ctx, argv[0])))
SIMPLE1(clearStencil, glClearStencil(I(ctx, argv[0])))
SIMPLE1(cullFace, glCullFace(U(ctx, argv[0])))
SIMPLE1(depthFunc, glDepthFunc(U(ctx, argv[0])))
SIMPLE1(depthMask, glDepthMask((GLboolean)B(ctx, argv[0])))
SIMPLE1(disable, glDisable(U(ctx, argv[0])))
SIMPLE1(enable, glEnable(U(ctx, argv[0])))
SIMPLE1(frontFace, glFrontFace(U(ctx, argv[0])))
SIMPLE1(generateMipmap, TIMED(glGenerateMipmap(U(ctx, argv[0]))))
SIMPLE1(lineWidth, glLineWidth((GLfloat)F(ctx, argv[0])))
SIMPLE1(stencilMask, glStencilMask(U(ctx, argv[0])))
SIMPLE1(enableVertexAttribArray, glEnableVertexAttribArray(U(ctx, argv[0])))
SIMPLE1(disableVertexAttribArray, glDisableVertexAttribArray(U(ctx, argv[0])))
SIMPLE1(finish, glFinish())
// flush() is a hint in WebGL and returns at once in Chrome; on Piglet glFlush waits for the GPU
// (run 5: 12 ms on every MV frame, half of the 33 ms frame). MV and PIXI call it after each
// render, and our present flushes anyway, so it does nothing here. MVMZ_GL_FLUSH=1: the real one.
static int g_real_flush;
SIMPLE1(flush, if (g_real_flush) glFlush())
SIMPLE1(hint, glHint(U(ctx, argv[0]), U(ctx, argv[1])))
SIMPLE1(blendFunc, glBlendFunc(U(ctx, argv[0]), U(ctx, argv[1])))
SIMPLE1(blendEquationSeparate, glBlendEquationSeparate(U(ctx, argv[0]), U(ctx, argv[1])))
SIMPLE1(depthRange, glDepthRangef((GLfloat)F(ctx, argv[0]), (GLfloat)F(ctx, argv[1])))
SIMPLE1(polygonOffset, glPolygonOffset((GLfloat)F(ctx, argv[0]), (GLfloat)F(ctx, argv[1])))
SIMPLE1(sampleCoverage, glSampleCoverage((GLfloat)F(ctx, argv[0]), (GLboolean)B(ctx, argv[1])))
SIMPLE1(stencilMaskSeparate, glStencilMaskSeparate(U(ctx, argv[0]), U(ctx, argv[1])))
SIMPLE1(blendColor, glBlendColor((GLfloat)F(ctx, argv[0]), (GLfloat)F(ctx, argv[1]), (GLfloat)F(ctx, argv[2]), (GLfloat)F(ctx, argv[3])))
SIMPLE1(clearColor, glClearColor((GLfloat)F(ctx, argv[0]), (GLfloat)F(ctx, argv[1]), (GLfloat)F(ctx, argv[2]), (GLfloat)F(ctx, argv[3])))
SIMPLE1(colorMask, glColorMask((GLboolean)B(ctx, argv[0]), (GLboolean)B(ctx, argv[1]), (GLboolean)B(ctx, argv[2]), (GLboolean)B(ctx, argv[3])))
SIMPLE1(scissor, glScissor(I(ctx, argv[0]), I(ctx, argv[1]), I(ctx, argv[2]), I(ctx, argv[3])))
SIMPLE1(viewport, glViewport(I(ctx, argv[0]), I(ctx, argv[1]), I(ctx, argv[2]), I(ctx, argv[3])))
SIMPLE1(blendFuncSeparate, glBlendFuncSeparate(U(ctx, argv[0]), U(ctx, argv[1]), U(ctx, argv[2]), U(ctx, argv[3])))
SIMPLE1(stencilFunc, glStencilFunc(U(ctx, argv[0]), I(ctx, argv[1]), U(ctx, argv[2])))
SIMPLE1(stencilOp, glStencilOp(U(ctx, argv[0]), U(ctx, argv[1]), U(ctx, argv[2])))
SIMPLE1(stencilFuncSeparate, glStencilFuncSeparate(U(ctx, argv[0]), U(ctx, argv[1]), I(ctx, argv[2]), U(ctx, argv[3])))
SIMPLE1(stencilOpSeparate, glStencilOpSeparate(U(ctx, argv[0]), U(ctx, argv[1]), U(ctx, argv[2]), U(ctx, argv[3])))
SIMPLE1(texParameteri, glTexParameteri(U(ctx, argv[0]), U(ctx, argv[1]), I(ctx, argv[2])))
SIMPLE1(texParameterf, glTexParameterf(U(ctx, argv[0]), U(ctx, argv[1]), (GLfloat)F(ctx, argv[2])))
SIMPLE1(vertexAttrib1f, glVertexAttrib1f(U(ctx, argv[0]), (GLfloat)F(ctx, argv[1])))
SIMPLE1(vertexAttrib2f, glVertexAttrib2f(U(ctx, argv[0]), (GLfloat)F(ctx, argv[1]), (GLfloat)F(ctx, argv[2])))
SIMPLE1(vertexAttrib3f, glVertexAttrib3f(U(ctx, argv[0]), (GLfloat)F(ctx, argv[1]), (GLfloat)F(ctx, argv[2]), (GLfloat)F(ctx, argv[3])))
SIMPLE1(vertexAttrib4f, glVertexAttrib4f(U(ctx, argv[0]), (GLfloat)F(ctx, argv[1]), (GLfloat)F(ctx, argv[2]), (GLfloat)F(ctx, argv[3]), (GLfloat)F(ctx, argv[4])))
SIMPLE1(vertexAttribPointer, glVertexAttribPointer(U(ctx, argv[0]), I(ctx, argv[1]), U(ctx, argv[2]), (GLboolean)B(ctx, argv[3]), I(ctx, argv[4]), (const void *)(intptr_t)F(ctx, argv[5])))
SIMPLE1(copyTexImage2D, glCopyTexImage2D(U(ctx, argv[0]), I(ctx, argv[1]), U(ctx, argv[2]), I(ctx, argv[3]), I(ctx, argv[4]), I(ctx, argv[5]), I(ctx, argv[6]), I(ctx, argv[7])))
SIMPLE1(copyTexSubImage2D, glCopyTexSubImage2D(U(ctx, argv[0]), I(ctx, argv[1]), I(ctx, argv[2]), I(ctx, argv[3]), I(ctx, argv[4]), I(ctx, argv[5]), I(ctx, argv[6]), I(ctx, argv[7])))

FN(activeTexture)
{
    CTX;
    uint32_t t = U(ctx, argv[0]);
    if (t >= GL_TEXTURE0 && t < GL_TEXTURE0 + MAX_UNITS)
        c->unit = (int)(t - GL_TEXTURE0);
    glActiveTexture(t);
    return MJS_UNDEFINED;
}

static inline void note_draw(WglCtx *c)
{
    mvmz_webgl_stats.draws++;
    g_draw_serial++;
    if (mjs_is_null(c->fb)) {
        g_main = c;
        c->drawn = 1;
    }
}

FN(clear)
{
    CTX;
    TIMED(glClear(U(ctx, argv[0])));
    if (mjs_is_null(c->fb)) {
        g_main = c;
        c->drawn = 1;
    }
    return MJS_UNDEFINED;
}

FN(drawArrays)
{
    CTX;
    TIMED(glDrawArrays(U(ctx, argv[0]), I(ctx, argv[1]), I(ctx, argv[2])));
    gl_check("drawArrays");
    note_draw(c);
    return MJS_UNDEFINED;
}

FN(drawElements)
{
    CTX;
    TIMED(glDrawElements(U(ctx, argv[0]), I(ctx, argv[1]), U(ctx, argv[2]), (const void *)(intptr_t)F(ctx, argv[3])));
    gl_check("drawElements");
    note_draw(c);
    return MJS_UNDEFINED;
}

FN(getError)
{
    CTX;
    if (c->error) {
        GLenum e = c->error;
        c->error = 0;
        return mjs_new_uint32(ctx, e);
    }
    return mjs_new_uint32(ctx, glGetError());
}

static void synth_error(WglCtx *c, GLenum e)
{
    if (!c->error)
        c->error = e;
}

// Bytes GL reads (unpack) or writes (pack) for a w x h image: rows padded to the alignment, the
// last one not. 0 for a format/type pair WebGL 1 does not have (nothing is read or written then).
static uint64_t image_bytes(int32_t w, int32_t h, uint32_t fmt, uint32_t type, GLenum align_name)
{
    if (w < 0 || h < 0)
        return 0;
    uint64_t comps = fmt == GL_RGBA ? 4 : fmt == GL_RGB ? 3 : fmt == GL_LUMINANCE_ALPHA ? 2
                   : (fmt == GL_ALPHA || fmt == GL_LUMINANCE) ? 1 : 0;
    uint64_t bpp;
    switch (type) {
    case GL_UNSIGNED_BYTE: bpp = comps; break;
    case GL_UNSIGNED_SHORT_5_6_5: bpp = fmt == GL_RGB ? 2 : 0; break;
    case GL_UNSIGNED_SHORT_4_4_4_4: case GL_UNSIGNED_SHORT_5_5_5_1: bpp = fmt == GL_RGBA ? 2 : 0; break;
    case GL_FLOAT: bpp = comps * 4; break;
    case 0x8D61: bpp = comps * 2; break;   // HALF_FLOAT_OES
    default: bpp = 0;
    }
    if (!bpp)
        return 0;
    if (!w || !h)
        return 1;   // nothing to transfer, but a valid pair
    GLint align = 4;
    glGetIntegerv(align_name, &align);
    if (align != 1 && align != 2 && align != 4 && align != 8)
        align = 8;
    uint64_t row = (uint64_t)w * bpp, padded = (row + (uint64_t)align - 1) / (uint64_t)align * (uint64_t)align;
    return padded * (uint64_t)(h - 1) + row;
}

FN(isEnabled)
{
    CTX;
    return mjs_new_bool(ctx, glIsEnabled(U(ctx, argv[0])));
}

FN(isContextLost)
{
    WglCtx *c = mjs_get_opaque2(ctx, this_val, g_ctx_class);
    if (!c)
        return MJS_EXCEPTION;
    return mjs_new_bool(ctx, c->lost);
}

FN(pixelStorei)
{
    CTX;
    uint32_t p = U(ctx, argv[0]);
    int32_t v = I(ctx, argv[1]);
    switch (p) {
    case WEBGL_UNPACK_FLIP_Y: c->flip_y = v != 0; break;
    case WEBGL_UNPACK_PREMULTIPLY_ALPHA: c->premul = v != 0; break;
    case WEBGL_UNPACK_COLORSPACE_CONVERSION: c->colorspace = v; break;
    default: glPixelStorei(p, v);
    }
    return MJS_UNDEFINED;
}

// ------------------------------------------------------------------ objects
#define CREATE(fname, kind, gen)                \
    FN(fname)                                   \
    {                                           \
        CTX;                                    \
        GLuint n = 0;                           \
        gen;                                    \
        return new_obj(ctx, kind, n);           \
    }
CREATE(createBuffer, K_BUFFER, glGenBuffers(1, &n))
CREATE(createTexture, K_TEXTURE, glGenTextures(1, &n))
CREATE(createFramebuffer, K_FRAMEBUFFER, glGenFramebuffers(1, &n))
CREATE(createRenderbuffer, K_RENDERBUFFER, glGenRenderbuffers(1, &n))
CREATE(createProgram, K_PROGRAM, n = glCreateProgram())

FN(createShader)
{
    CTX;
    GLuint n = glCreateShader(U(ctx, argv[0]));
    return n ? new_obj(ctx, K_SHADER, n) : MJS_NULL;
}

// clear every shadow slot that holds `v`
static void unshadow(mjs_ctx *ctx, mjs_val owner, WglCtx *c, mjs_val v)
{
    mjs_ref *slots[] = {&c->fb, &c->array_buf, &c->elem_buf, &c->rb, &c->program, &c->vao};
    for (size_t i = 0; i < sizeof slots / sizeof slots[0]; i++)
        if (mjs_same_object(*slots[i], v))
            set_shadow(ctx, owner, slots[i], MJS_NULL);
    for (int i = 0; i < MAX_UNITS; i++) {
        if (mjs_same_object(c->tex2d[i], v))
            set_shadow(ctx, owner, &c->tex2d[i], MJS_NULL);
        if (mjs_same_object(c->cube[i], v))
            set_shadow(ctx, owner, &c->cube[i], MJS_NULL);
    }
}

static mjs_val delete_obj(mjs_ctx *ctx, mjs_val this_val, mjs_val v, int kind)
{
    CTX;
    if (mjs_is_null(v) || mjs_is_undefined(v))
        return MJS_UNDEFINED;
    GlObj *o = mjs_get_opaque(v, k_class_id[kind]);
    if (!o)
        return TYPE_ERR();
    if (o->deleted)
        return MJS_UNDEFINED;
    o->deleted = 1;
    free(o->shadow);
    o->shadow = NULL;
    o->size = 0;
    mjs_set_extra_memory(ctx, v, 0);   // its GL storage goes now
    GLuint n = o->name;
    int was_fb = kind == K_FRAMEBUFFER && mjs_same_object(c->fb, v);
    unshadow(ctx, this_val, c, v);
    switch (kind) {
    case K_BUFFER: glDeleteBuffers(1, &n); break;
    case K_TEXTURE: glDeleteTextures(1, &n); tex_forget(o); break;
    case K_FRAMEBUFFER:
        glDeleteFramebuffers(1, &n);
        if (was_fb)   // deleting the bound framebuffer reverts to the default one
            bind_current_fb(ctx, c);
        break;
    case K_RENDERBUFFER: glDeleteRenderbuffers(1, &n); break;
    case K_SHADER: glDeleteShader(n); break;
    case K_PROGRAM: glDeleteProgram(n); break;
    case K_VAO: if (p_glDeleteVertexArraysOES) p_glDeleteVertexArraysOES(1, &n); break;
    }
    return MJS_UNDEFINED;
}
FN(deleteBuffer) { return delete_obj(ctx, this_val, argv[0], K_BUFFER); }
FN(deleteTexture) { return delete_obj(ctx, this_val, argv[0], K_TEXTURE); }
FN(deleteFramebuffer) { return delete_obj(ctx, this_val, argv[0], K_FRAMEBUFFER); }
FN(deleteRenderbuffer) { return delete_obj(ctx, this_val, argv[0], K_RENDERBUFFER); }
FN(deleteShader) { return delete_obj(ctx, this_val, argv[0], K_SHADER); }
FN(deleteProgram) { return delete_obj(ctx, this_val, argv[0], K_PROGRAM); }

static mjs_val is_obj(mjs_ctx *ctx, mjs_val this_val, mjs_val v, int kind)
{
    CTX;
    GlObj *o = mjs_get_opaque(v, k_class_id[kind]);
    return mjs_new_bool(ctx, o && !o->deleted && o->name);
}
FN(isBuffer) { return is_obj(ctx, this_val, argv[0], K_BUFFER); }
FN(isTexture) { return is_obj(ctx, this_val, argv[0], K_TEXTURE); }
FN(isFramebuffer) { return is_obj(ctx, this_val, argv[0], K_FRAMEBUFFER); }
FN(isRenderbuffer) { return is_obj(ctx, this_val, argv[0], K_RENDERBUFFER); }
FN(isShader) { return is_obj(ctx, this_val, argv[0], K_SHADER); }
FN(isProgram) { return is_obj(ctx, this_val, argv[0], K_PROGRAM); }

FN(bindBuffer)
{
    CTX;
    uint32_t target = U(ctx, argv[0]);
    GLuint n;
    if (obj_arg(ctx, argv[1], K_BUFFER, &n))
        return TYPE_ERR();
    glBindBuffer(target, n);
    set_shadow(ctx, this_val, target == GL_ELEMENT_ARRAY_BUFFER ? &c->elem_buf : &c->array_buf, argv[1]);
    return MJS_UNDEFINED;
}

FN(bindTexture)
{
    CTX;
    uint32_t target = U(ctx, argv[0]);
    GLuint n;
    if (obj_arg(ctx, argv[1], K_TEXTURE, &n))
        return TYPE_ERR();
    glBindTexture(target, n);
    set_shadow(ctx, this_val, target == GL_TEXTURE_CUBE_MAP ? &c->cube[c->unit] : &c->tex2d[c->unit], argv[1]);
    return MJS_UNDEFINED;
}

FN(bindFramebuffer)
{
    CTX;
    GLuint n;
    if (obj_arg(ctx, argv[1], K_FRAMEBUFFER, &n))
        return TYPE_ERR();
    set_shadow(ctx, this_val, &c->fb, argv[1]);
    if (!n) {
        ensure_default_fb(ctx, c);
        n = c->fbo;
    }
    glBindFramebuffer(GL_FRAMEBUFFER, n);
    return MJS_UNDEFINED;
}

FN(bindRenderbuffer)
{
    CTX;
    GLuint n;
    if (obj_arg(ctx, argv[1], K_RENDERBUFFER, &n))
        return TYPE_ERR();
    glBindRenderbuffer(GL_RENDERBUFFER, n);
    set_shadow(ctx, this_val, &c->rb, argv[1]);
    return MJS_UNDEFINED;
}

// Buffers. Writing into a buffer the GPU may still read from makes Piglet wait for that GPU work
// (PS4 run 1/2: ~3.4 ms per small bufferSubData, 16.7 ms per frame for PIXI's batches). So the
// binding keeps a copy of every ARRAY/ELEMENT buffer, and a bufferSubData that comes after any draw
// since the buffer was last written re-creates the GL storage with glBufferData (the driver gives
// it fresh memory: no wait) from the copy. Benchmark (run 2, 60 x 30 quads): 204 ms/frame with
// bufferSubData into the in-use buffer, 0.45 ms with bufferData.
static mjs_val bound_buffer_obj(WglCtx *c, uint32_t target)
{
    return target == GL_ELEMENT_ARRAY_BUFFER ? c->elem_buf : target == GL_ARRAY_BUFFER ? c->array_buf : MJS_NULL;
}

static GlObj *bound_buffer(WglCtx *c, uint32_t target)
{
    mjs_val v = bound_buffer_obj(c, target);
    if (!mjs_is_object(v))
        return NULL;
    GlObj *o = mjs_get_opaque(v, k_class_id[K_BUFFER]);
    return o && !o->deleted ? o : NULL;
}

// the native memory a buffer object holds (GL storage and our copy), for the JS collector
static void buffer_extra(mjs_ctx *ctx, WglCtx *c, uint32_t target, size_t len)
{
    mjs_val v = bound_buffer_obj(c, target);
    if (mjs_is_object(v))
        mjs_set_extra_memory(ctx, v, 2 * len);
}

static void shadow_set(GlObj *o, const void *data, size_t len, uint32_t usage)
{
    if (!o)
        return;
    if (len != o->size || !o->shadow) {
        free(o->shadow);
        o->shadow = malloc(len ? len : 1);
        o->size = o->shadow ? len : 0;
    }
    if (o->shadow) {
        if (data)
            memcpy(o->shadow, data, len);
        else
            memset(o->shadow, 0, len);
    }
    o->usage = usage;
    o->upload_serial = g_draw_serial;
}

FN(bufferData)
{
    CTX;
    uint32_t target = U(ctx, argv[0]), usage = U(ctx, argv[2]);
    GlObj *o = bound_buffer(c, target);
    if (mjs_is_number(argv[1])) {
        double n = F(ctx, argv[1]);
        if (n < 0)
            n = 0;
        // WebGL zero-fills a buffer created by size
        void *z = calloc(1, (size_t)n ? (size_t)n : 1);
        TIMED(glBufferData(target, (GLsizeiptr)n, z, usage));
        free(z);
        mvmz_webgl_stats.buf_bytes += (uint64_t)n;
        shadow_set(o, NULL, (size_t)n, usage);
        buffer_extra(ctx, c, target, (size_t)n);
        return MJS_UNDEFINED;
    }
    uint8_t *p;
    size_t len;
    if (get_bytes(ctx, argv[1], &p, &len))
        return TYPE_ERR();
    TIMED(glBufferData(target, (GLsizeiptr)len, p, usage));
    mvmz_webgl_stats.buf_bytes += len;
    shadow_set(o, p, len, usage);
    buffer_extra(ctx, c, target, len);
    return MJS_UNDEFINED;
}

FN(bufferSubData)
{
    CTX;
    uint8_t *p;
    size_t len;
    uint32_t target = U(ctx, argv[0]);
    double off = F(ctx, argv[1]);
    if (get_bytes(ctx, argv[2], &p, &len))
        return TYPE_ERR();
    GlObj *o = bound_buffer(c, target);
    if (o && o->shadow && off >= 0 && (size_t)off + len <= o->size) {
        memcpy(o->shadow + (size_t)off, p, len);
        if (!g_bufsub_plain && o->upload_serial != g_draw_serial) {
            TIMED(glBufferData(target, (GLsizeiptr)o->size, o->shadow, o->usage));
            o->upload_serial = g_draw_serial;
            mvmz_webgl_stats.realloc_n++;
            mvmz_webgl_stats.realloc_bytes += o->size;
            mvmz_webgl_stats.buf_bytes += o->size;
            return MJS_UNDEFINED;
        }
    }
    TIMED(glBufferSubData(target, (GLintptr)off, (GLsizeiptr)len, p));
    mvmz_webgl_stats.buf_bytes += len;
    return MJS_UNDEFINED;
}

FN(getBufferParameter)
{
    CTX;
    GLint v = 0;
    glGetBufferParameteriv(U(ctx, argv[0]), U(ctx, argv[1]), &v);
    return mjs_new_int32(ctx, v);
}

FN(getTexParameter)
{
    CTX;
    GLint v = 0;
    glGetTexParameteriv(U(ctx, argv[0]), U(ctx, argv[1]), &v);
    return mjs_new_int32(ctx, v);
}

FN(framebufferTexture2D)
{
    CTX;
    GLuint n;
    if (obj_arg(ctx, argv[3], K_TEXTURE, &n))
        return TYPE_ERR();
    glFramebufferTexture2D(U(ctx, argv[0]), U(ctx, argv[1]), U(ctx, argv[2]), n, I(ctx, argv[4]));
    return MJS_UNDEFINED;
}

FN(framebufferRenderbuffer)
{
    CTX;
    GLuint n;
    if (obj_arg(ctx, argv[3], K_RENDERBUFFER, &n))
        return TYPE_ERR();
    uint32_t target = U(ctx, argv[0]), att = U(ctx, argv[1]), rbt = U(ctx, argv[2]);
    if (att == WEBGL_DEPTH_STENCIL_ATTACHMENT) {
        if (g_has_packed_ds)
            glFramebufferRenderbuffer(target, GL_DEPTH_ATTACHMENT, rbt, n);
        glFramebufferRenderbuffer(target, GL_STENCIL_ATTACHMENT, rbt, n);
    } else {
        glFramebufferRenderbuffer(target, att, rbt, n);
    }
    return MJS_UNDEFINED;
}

FN(renderbufferStorage)
{
    CTX;
    uint32_t fmt = U(ctx, argv[1]);
    if (fmt == WEBGL_DEPTH_STENCIL)
        fmt = g_has_packed_ds ? GL_DEPTH24_STENCIL8_OES : GL_STENCIL_INDEX8;
    int32_t w = I(ctx, argv[2]), h = I(ctx, argv[3]);
    glRenderbufferStorage(U(ctx, argv[0]), fmt, w, h);
    if (mjs_is_object(c->rb) && w > 0 && h > 0)   // for the JS collector; 4 bytes per pixel at most
        mjs_set_extra_memory(ctx, c->rb, (size_t)w * (size_t)h * 4);
    return MJS_UNDEFINED;
}

FN(getRenderbufferParameter)
{
    CTX;
    GLint v = 0;
    glGetRenderbufferParameteriv(U(ctx, argv[0]), U(ctx, argv[1]), &v);
    return mjs_new_int32(ctx, v);
}

FN(checkFramebufferStatus)
{
    CTX;
    return mjs_new_uint32(ctx, glCheckFramebufferStatus(U(ctx, argv[0])));
}

FN(getFramebufferAttachmentParameter)
{
    CTX;
    GLint v = 0;
    glGetFramebufferAttachmentParameteriv(U(ctx, argv[0]), U(ctx, argv[1]), U(ctx, argv[2]), &v);
    return mjs_new_int32(ctx, v);
}

// ------------------------------------------------------------------ shader identifiers
// WebGL shaders are GLSL ES 1.00. Piglet's compiler (Shacc) also reserves later GLSL keywords that
// ES 1.00 leaves free, and PIXI 4/5 and MZ name variables `sample` (first PS4 run, 2026-12-10:
// "expected identifier, found '='"). Such identifiers get a suffix in the shader source, and the
// names scripts pass to or get from the GL (uniforms, attributes) are mapped the same way.
static const char *const k_reserved[] = {"sample", "patch", "centroid", "smooth", "layout", "subroutine",
                                         "precise", "buffer", "shared", "coherent", "restrict", "readonly",
                                         "writeonly", "noperspective", "resource", "atomic_uint", NULL};
#define RENAME_SUFFIX "_mvmz"

static int is_id_start(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}
static int is_id_char(char c)
{
    return is_id_start(c) || (c >= '0' && c <= '9');
}
static int reserved_word(const char *p, size_t n)
{
    for (int i = 0; k_reserved[i]; i++)
        if (strlen(k_reserved[i]) == n && !memcmp(k_reserved[i], p, n))
            return 1;
    return 0;
}

// Copies src with every reserved identifier renamed (forward) or with the suffix taken off again
// (!forward). Returns a malloc'd string, or NULL if nothing changes.
static char *rename_ids(const char *src, size_t len, int forward)
{
    size_t slen = strlen(RENAME_SUFFIX), extra = 0;
    int found = 0;
    for (size_t i = 0; i < len;) {
        if (is_id_start(src[i]) && (i == 0 || !is_id_char(src[i - 1]))) {
            size_t j = i;
            while (j < len && is_id_char(src[j]))
                j++;
            if (forward ? reserved_word(src + i, j - i)
                        : (j - i > slen && !memcmp(src + j - slen, RENAME_SUFFIX, slen) &&
                           reserved_word(src + i, j - i - slen))) {
                found++;
                extra += slen;
            }
            i = j;
        } else {
            i++;
        }
    }
    if (!found)
        return NULL;
    char *out = malloc(len + extra + 1), *o = out;
    if (!out)
        return NULL;
    for (size_t i = 0; i < len;) {
        if (is_id_start(src[i]) && (i == 0 || !is_id_char(src[i - 1]))) {
            size_t j = i;
            while (j < len && is_id_char(src[j]))
                j++;
            if (forward && reserved_word(src + i, j - i)) {
                memcpy(o, src + i, j - i);
                o += j - i;
                memcpy(o, RENAME_SUFFIX, slen);
                o += slen;
            } else if (!forward && j - i > slen && !memcmp(src + j - slen, RENAME_SUFFIX, slen) &&
                       reserved_word(src + i, j - i - slen)) {
                memcpy(o, src + i, j - i - slen);
                o += j - i - slen;
            } else {
                memcpy(o, src + i, j - i);
                o += j - i;
            }
            i = j;
        } else {
            *o++ = src[i++];
        }
    }
    *o = 0;
    return out;
}

// Precision: desktop Chrome runs every float at 32 bits whatever the shader asks, and games are
// tested there. Mesa (and maybe other GLES drivers) really runs mediump at 16 bits, which is one
// texel of a 2048 texture near 1.0: MZ's tilemap with VisuStella's mipmapped tile textures
// sampled level 1 in stripes. So mediump and lowp become highp when the fragment shader has a
// 32-bit highp float (checked once).
static int g_promote = -1;

static int promote_precision(void)
{
    if (g_promote < 0) {
        GLint range[2] = {0, 0}, prec = 0;
        glGetShaderPrecisionFormat(GL_FRAGMENT_SHADER, GL_HIGH_FLOAT, range, &prec);
        g_promote = prec >= 23;
        mvmz_log("webgl: %s", g_promote ? "mediump/lowp shaders run at highp (as in desktop Chrome)"
                                        : "no highp in fragment shaders: mediump stays as is");
    }
    return g_promote;
}

// Copies src with the words mediump and lowp replaced by highp. Returns a malloc'd string, or
// NULL if there are none.
static char *precision_to_highp(const char *src, size_t len)
{
    size_t extra = 0;
    int found = 0;
    for (size_t i = 0; i < len;) {
        if (is_id_start(src[i]) && (i == 0 || !is_id_char(src[i - 1]))) {
            size_t j = i;
            while (j < len && is_id_char(src[j]))
                j++;
            if (j - i == 7 && !memcmp(src + i, "mediump", 7))
                found++;
            else if (j - i == 4 && !memcmp(src + i, "lowp", 4))
                found++, extra++;
            i = j;
        } else {
            i++;
        }
    }
    if (!found)
        return NULL;
    char *out = malloc(len + extra + 1), *o = out;
    if (!out)
        return NULL;
    for (size_t i = 0; i < len;) {
        if (is_id_start(src[i]) && (i == 0 || !is_id_char(src[i - 1]))) {
            size_t j = i;
            while (j < len && is_id_char(src[j]))
                j++;
            if ((j - i == 7 && !memcmp(src + i, "mediump", 7)) || (j - i == 4 && !memcmp(src + i, "lowp", 4))) {
                memcpy(o, "highp", 5);
                o += 5;
            } else {
                memcpy(o, src + i, j - i);
                o += j - i;
            }
            i = j;
        } else {
            *o++ = src[i++];
        }
    }
    *o = 0;
    return out;
}

void mvmz_webgl_check_errors(const char *where)
{
    static int logged;
    GLenum e;
    if (g_pending_error && logged < 20) {
        logged++;
        mvmz_log("webgl: GL error 0x%04x (%s)", g_pending_error, where);
    }
    g_pending_error = 0;
    while ((e = glGetError()) != GL_NO_ERROR)
        if (logged < 20) {
            logged++;
            mvmz_log("webgl: GL error 0x%04x (%s)", e, where);
        }
}

char *mvmz_webgl_fix_glsl(const char *src, size_t len)
{
    return rename_ids(src, len, 1);
}

// A uniform/attribute name from a script as the GL knows it. Free with free_name().
static const char *gl_name(mjs_ctx *ctx, mjs_val v, char **owned)
{
    *owned = NULL;
    size_t len;
    const char *name = mjs_to_cstring_len(ctx, &len, v);
    if (!name)
        return NULL;
    char *r = rename_ids(name, len, 1);
    if (r) {
        mjs_free_cstring(ctx, name);
        *owned = r;
        return r;
    }
    return name;
}
static void free_name(mjs_ctx *ctx, const char *name, char *owned)
{
    if (owned)
        free(owned);
    else if (name)
        mjs_free_cstring(ctx, name);
}

// ------------------------------------------------------------------ shaders and programs
static GLuint shader_arg(mjs_ctx *ctx, mjs_val v, int kind, int *bad)
{
    GLuint n = 0;
    *bad = obj_arg(ctx, v, kind, &n) != 0 || mjs_is_null(v) || mjs_is_undefined(v);
    return n;
}

FN(shaderSource)
{
    CTX;
    int bad;
    GLuint s = shader_arg(ctx, argv[0], K_SHADER, &bad);
    if (bad)
        return TYPE_ERR();
    size_t len;
    const char *src = mjs_to_cstring_len(ctx, &len, argv[1]);
    if (!src)
        return MJS_EXCEPTION;
    // WebGL GLSL ES 1.00 goes to GLES2 as is (both are GLSL ES 1.00), but for reserved words
    // and precision (promote_precision)
    char *renamed = rename_ids(src, len, 1);
    const char *cur = renamed ? renamed : src;
    char *promoted = promote_precision() ? precision_to_highp(cur, renamed ? strlen(renamed) : len) : NULL;
    if (promoted)
        cur = promoted;
    const GLchar *srcs[1] = {cur};
    GLint lens[1] = {(GLint)(cur == src ? len : strlen(cur))};
    glShaderSource(s, 1, srcs, lens);
    free(promoted);
    free(renamed);
    mjs_free_cstring(ctx, src);
    return MJS_UNDEFINED;
}

FN(getShaderSource)
{
    CTX;
    int bad;
    GLuint s = shader_arg(ctx, argv[0], K_SHADER, &bad);
    if (bad)
        return TYPE_ERR();
    GLint len = 0;
    glGetShaderiv(s, GL_SHADER_SOURCE_LENGTH, &len);
    char *buf = malloc((size_t)len + 1);
    if (!buf)
        return mjs_throw_out_of_memory(ctx);
    buf[0] = 0;
    glGetShaderSource(s, len + 1, NULL, buf);
    char *orig = rename_ids(buf, strlen(buf), 0);
    mjs_val r = mjs_new_string(ctx, orig ? orig : buf);
    free(orig);
    free(buf);
    return r;
}

FN(compileShader)
{
    CTX;
    int bad;
    GLuint s = shader_arg(ctx, argv[0], K_SHADER, &bad);
    if (bad)
        return TYPE_ERR();
    TIMED(glCompileShader(s));
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[1024] = "";
        glGetShaderInfoLog(s, sizeof log, NULL, log);
        mvmz_log("webgl: shader compile failed: %s", log);
    }
    return MJS_UNDEFINED;
}

FN(getShaderParameter)
{
    CTX;
    int bad;
    GLuint s = shader_arg(ctx, argv[0], K_SHADER, &bad);
    if (bad)
        return TYPE_ERR();
    uint32_t p = U(ctx, argv[1]);
    GLint v = 0;
    glGetShaderiv(s, p, &v);
    if (p == GL_COMPILE_STATUS || p == GL_DELETE_STATUS)
        return mjs_new_bool(ctx, v);
    return mjs_new_int32(ctx, v);
}

static mjs_val info_log(mjs_ctx *ctx, GLuint n, int program)
{
    GLint len = 0;
    if (program)
        glGetProgramiv(n, GL_INFO_LOG_LENGTH, &len);
    else
        glGetShaderiv(n, GL_INFO_LOG_LENGTH, &len);
    char *buf = malloc((size_t)len + 1);
    if (!buf)
        return mjs_throw_out_of_memory(ctx);
    buf[0] = 0;
    if (program)
        glGetProgramInfoLog(n, len + 1, NULL, buf);
    else
        glGetShaderInfoLog(n, len + 1, NULL, buf);
    mjs_val r = mjs_new_string(ctx, buf);
    free(buf);
    return r;
}

FN(getShaderInfoLog)
{
    CTX;
    int bad;
    GLuint s = shader_arg(ctx, argv[0], K_SHADER, &bad);
    return bad ? TYPE_ERR() : info_log(ctx, s, 0);
}

FN(getProgramInfoLog)
{
    CTX;
    int bad;
    GLuint p = shader_arg(ctx, argv[0], K_PROGRAM, &bad);
    return bad ? TYPE_ERR() : info_log(ctx, p, 1);
}

FN(attachShader)
{
    CTX;
    int b1, b2;
    GLuint p = shader_arg(ctx, argv[0], K_PROGRAM, &b1), s = shader_arg(ctx, argv[1], K_SHADER, &b2);
    if (b1 || b2)
        return TYPE_ERR();
    glAttachShader(p, s);
    return MJS_UNDEFINED;
}

FN(detachShader)
{
    CTX;
    int b1, b2;
    GLuint p = shader_arg(ctx, argv[0], K_PROGRAM, &b1), s = shader_arg(ctx, argv[1], K_SHADER, &b2);
    if (b1 || b2)
        return TYPE_ERR();
    glDetachShader(p, s);
    return MJS_UNDEFINED;
}

FN(getAttachedShaders)
{
    CTX;
    return mjs_new_array(ctx);   // not used by the measured games
}

// ------------------------------------------------------------------ active uniforms
// Scripts see the active uniforms in the WebGL form: one entry per uniform, arrays named
// "name[0]" with their full size. Drivers differ (GLES 2 lets them report arrays as "name" or
// "name[0]", and some list array elements one by one), and PIXI 4 crashes when a uniform it
// declared is missing from the list (PS4 run 2: syncUniforms in MV's ToneFilter on Shacc). So the
// binding builds the list itself at link time: the driver's entries merged per array, plus any
// uniform declared in the shader sources that the driver left out but still has a location for.
// Every program whose list differs from the driver's is logged once.
static const struct { const char *glsl; GLenum type; } k_glsl_types[] = {
    {"float", GL_FLOAT}, {"vec2", GL_FLOAT_VEC2}, {"vec3", GL_FLOAT_VEC3}, {"vec4", GL_FLOAT_VEC4},
    {"int", GL_INT}, {"ivec2", GL_INT_VEC2}, {"ivec3", GL_INT_VEC3}, {"ivec4", GL_INT_VEC4},
    {"bool", GL_BOOL}, {"bvec2", GL_BOOL_VEC2}, {"bvec3", GL_BOOL_VEC3}, {"bvec4", GL_BOOL_VEC4},
    {"mat2", GL_FLOAT_MAT2}, {"mat3", GL_FLOAT_MAT3}, {"mat4", GL_FLOAT_MAT4},
    {"sampler2D", GL_SAMPLER_2D}, {"samplerCube", GL_SAMPLER_CUBE}, {NULL, 0}};

static int uni_find(const UniInfo *u, int n, const char *base, size_t blen)
{
    for (int i = 0; i < n; i++) {
        const char *b = strchr(u[i].name, '[');
        size_t l = b ? (size_t)(b - u[i].name) : strlen(u[i].name);
        if (l == blen && !memcmp(u[i].name, base, blen))
            return i;
    }
    return -1;
}

// Adds or merges one entry (GL names, before un-renaming). elem: array index in the name, -1 if none.
static void uni_add(UniInfo **u, int *n, int *cap, const char *base, size_t blen, int elem, GLint size, GLenum type)
{
    if (blen >= sizeof((*u)->name) - 4)
        return;
    int i = uni_find(*u, *n, base, blen);
    GLint total = elem >= 0 ? elem + size : size;
    if (i >= 0) {
        if (total > (*u)[i].size)
            (*u)[i].size = total;
    } else {
        if (*n == *cap) {
            *cap = *cap ? *cap * 2 : 16;
            *u = realloc(*u, sizeof **u * (size_t)*cap);
        }
        i = (*n)++;
        memcpy((*u)[i].name, base, blen);
        (*u)[i].name[blen] = 0;
        (*u)[i].size = total;
        (*u)[i].type = type;
        if (elem >= 0)   // remember it was an array
            (*u)[i].size = total > 1 ? total : 1, strcat((*u)[i].name, "[");
    }
}

// Declarations "uniform [precision] type a[, b[N]...];" in a GLSL source (comments skipped).
typedef void (*DeclFn)(void *ud, const char *type, size_t tlen, const char *name, size_t nlen, int size);
static void parse_uniform_decls(const char *s, DeclFn fn, void *ud)
{
    const char *p = s;
    while (*p) {
        if (p[0] == '/' && p[1] == '/') {
            while (*p && *p != '\n')
                p++;
            continue;
        }
        if (p[0] == '/' && p[1] == '*') {
            const char *e = strstr(p + 2, "*/");
            p = e ? e + 2 : p + strlen(p);
            continue;
        }
        if (!strncmp(p, "uniform", 7) && (p == s || !is_id_char(p[-1])) && !is_id_char(p[7])) {
            p += 7;
            const char *tok[2];
            size_t tl[2];
            int nt = 0;
            for (;;) {   // precision qualifier (optional) and type
                while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')
                    p++;
                const char *t = p;
                while (is_id_char(*p))
                    p++;
                if (p == t)
                    break;
                size_t l = (size_t)(p - t);
                if ((l == 4 && !memcmp(t, "lowp", 4)) || (l == 7 && !memcmp(t, "mediump", 7)) || (l == 5 && !memcmp(t, "highp", 5)))
                    continue;
                tok[nt] = t;
                tl[nt++] = l;
                break;
            }
            if (nt != 1)
                continue;
            for (;;) {   // names
                while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')
                    p++;
                const char *nm = p;
                while (is_id_char(*p))
                    p++;
                size_t nl = (size_t)(p - nm);
                if (!nl)
                    break;
                while (*p == ' ' || *p == '\t')
                    p++;
                int size = 0;   // 0: not an array
                if (*p == '[') {
                    size = atoi(p + 1);
                    if (size <= 0)
                        size = -1;   // not a literal: size unknown
                    while (*p && *p != ']')
                        p++;
                    if (*p)
                        p++;
                }
                fn(ud, tok[0], tl[0], nm, nl, size);
                while (*p == ' ' || *p == '\t')
                    p++;
                if (*p != ',')
                    break;
                p++;
            }
            continue;
        }
        p++;
    }
}

typedef struct {
    GLuint prog;
    UniInfo **u;
    int *n, *cap;
    int added;
} DeclCtx;

static void decl_cb(void *ud, const char *type, size_t tlen, const char *name, size_t nlen, int size)
{
    DeclCtx *d = ud;
    if (uni_find(*d->u, *d->n, name, nlen) >= 0)
        return;
    GLenum t = 0;
    for (int i = 0; k_glsl_types[i].glsl; i++)
        if (strlen(k_glsl_types[i].glsl) == tlen && !memcmp(k_glsl_types[i].glsl, type, tlen))
            t = k_glsl_types[i].type;
    if (!t || size < 0 || nlen > 100)
        return;   // structs, or an array size we cannot read
    char nm[128];
    memcpy(nm, name, nlen);
    nm[nlen] = 0;
    if (glGetUniformLocation(d->prog, nm) < 0) {
        if (!size)
            return;
        strcat(nm, "[0]");
        if (glGetUniformLocation(d->prog, nm) < 0)
            return;   // really inactive (optimised out): browsers leave it out too
    }
    uni_add(d->u, d->n, d->cap, name, nlen, size ? 0 : -1, size ? size : 1, t);
    d->added++;
}

static void build_uniforms(GlObj *po)
{
    GLuint p = po->name;
    free(po->uni);
    po->uni = NULL;
    po->nuni = 0;
    GLint count = 0, maxlen = 0;
    glGetProgramiv(p, GL_ACTIVE_UNIFORMS, &count);
    glGetProgramiv(p, GL_ACTIVE_UNIFORM_MAX_LENGTH, &maxlen);
    UniInfo *u = NULL;
    int n = 0, cap = 0, merged = 0;
    char raw[2048];
    size_t rl = 0;
    raw[0] = 0;
    for (GLint i = 0; i < count; i++) {
        char name[256] = "";
        GLsizei len = 0;
        GLint size = 0;
        GLenum type = 0;
        glGetActiveUniform(p, (GLuint)i, sizeof name, &len, &size, &type, name);
        if (len <= 0)
            continue;
        if (rl < sizeof raw - 200)
            rl += (size_t)snprintf(raw + rl, sizeof raw - rl, "%s%s(%d,0x%x)", i ? " " : "", name, size, type);
        char *br = strchr(name, '[');
        int elem = -1;
        size_t blen = (size_t)len;
        if (br) {
            blen = (size_t)(br - name);
            elem = atoi(br + 1);
            if (elem > 0)
                merged = 1;
        } else if (size > 1) {
            elem = 0;
        }
        uni_add(&u, &n, &cap, name, blen, elem, size, type);
    }
    // uniforms declared in the sources that the driver did not list
    GLuint sh[4];
    GLsizei nsh = 0;
    glGetAttachedShaders(p, 4, &nsh, sh);
    DeclCtx d = {p, &u, &n, &cap, 0};
    for (GLsizei i = 0; i < nsh; i++) {
        GLint sl = 0;
        glGetShaderiv(sh[i], GL_SHADER_SOURCE_LENGTH, &sl);
        char *src = malloc((size_t)sl + 1);
        if (!src)
            continue;
        src[0] = 0;
        glGetShaderSource(sh[i], sl + 1, NULL, src);
        parse_uniform_decls(src, decl_cb, &d);
        free(src);
    }
    // array entries end in "[" so far (see uni_add): make them "name[0]"
    for (int i = 0; i < n; i++) {
        size_t l = strlen(u[i].name);
        if (l && u[i].name[l - 1] == '[')
            memcpy(u[i].name + l, "0]", 3);
        else if (u[i].size > 1)
            strcat(u[i].name, "[0]");
    }
    po->uni = u;
    po->nuni = n;
    static int logged;
    if ((merged || d.added || n != count) && logged < 30) {
        logged++;
        char fixed[2048];
        size_t fl = 0;
        fixed[0] = 0;
        for (int i = 0; i < n && fl < sizeof fixed - 200; i++)
            fl += (size_t)snprintf(fixed + fl, sizeof fixed - fl, "%s%s(%d,0x%x)", i ? " " : "", u[i].name, u[i].size, u[i].type);
        mvmz_log("webgl: program %u: driver listed %d uniform(s): %s", p, count, raw);
        mvmz_log("webgl: program %u: reported as %d: %s", p, n, fixed);
    } else if (g_gl_debug) {
        mvmz_log("webgl: program %u uniforms: %s", p, raw);
    }
}

FN(linkProgram)
{
    CTX;
    int bad;
    GLuint p = shader_arg(ctx, argv[0], K_PROGRAM, &bad);
    if (bad)
        return TYPE_ERR();
    TIMED(glLinkProgram(p));
    GLint ok = 0;
    glGetProgramiv(p, GL_LINK_STATUS, &ok);
    GlObj *po = mjs_get_opaque(argv[0], k_class_id[K_PROGRAM]);
    if (!ok) {
        char log[1024] = "";
        glGetProgramInfoLog(p, sizeof log, NULL, log);
        mvmz_log("webgl: program link failed: %s", log);
        if (po) {
            free(po->uni);
            po->uni = NULL;
            po->nuni = 0;
        }
    } else if (po) {
        build_uniforms(po);
    }
    return MJS_UNDEFINED;
}

FN(validateProgram)
{
    CTX;
    int bad;
    GLuint p = shader_arg(ctx, argv[0], K_PROGRAM, &bad);
    if (bad)
        return TYPE_ERR();
    glValidateProgram(p);
    return MJS_UNDEFINED;
}

FN(getProgramParameter)
{
    CTX;
    int bad;
    GLuint p = shader_arg(ctx, argv[0], K_PROGRAM, &bad);
    if (bad)
        return TYPE_ERR();
    uint32_t n = U(ctx, argv[1]);
    GLint v = 0;
    GlObj *po = mjs_get_opaque(argv[0], k_class_id[K_PROGRAM]);
    if (n == GL_ACTIVE_UNIFORMS && po && po->uni)
        return mjs_new_int32(ctx, po->nuni);
    glGetProgramiv(p, n, &v);
    if (n == GL_LINK_STATUS || n == GL_DELETE_STATUS || n == GL_VALIDATE_STATUS)
        return mjs_new_bool(ctx, v);
    return mjs_new_int32(ctx, v);
}

FN(useProgram)
{
    CTX;
    GLuint n;
    if (obj_arg(ctx, argv[0], K_PROGRAM, &n))
        return TYPE_ERR();
    glUseProgram(n);
    set_shadow(ctx, this_val, &c->program, argv[0]);
    return MJS_UNDEFINED;
}

FN(bindAttribLocation)
{
    CTX;
    int bad;
    GLuint p = shader_arg(ctx, argv[0], K_PROGRAM, &bad);
    if (bad)
        return TYPE_ERR();
    char *owned;
    const char *name = gl_name(ctx, argv[2], &owned);
    if (!name)
        return MJS_EXCEPTION;
    glBindAttribLocation(p, U(ctx, argv[1]), name);
    free_name(ctx, name, owned);
    return MJS_UNDEFINED;
}

FN(getAttribLocation)
{
    CTX;
    int bad;
    GLuint p = shader_arg(ctx, argv[0], K_PROGRAM, &bad);
    if (bad)
        return TYPE_ERR();
    char *owned;
    const char *name = gl_name(ctx, argv[1], &owned);
    if (!name)
        return MJS_EXCEPTION;
    GLint l = glGetAttribLocation(p, name);
    free_name(ctx, name, owned);
    return mjs_new_int32(ctx, l);
}

FN(getUniformLocation)
{
    CTX;
    int bad;
    GLuint p = shader_arg(ctx, argv[0], K_PROGRAM, &bad);
    if (bad)
        return TYPE_ERR();
    char *owned;
    const char *name = gl_name(ctx, argv[1], &owned);
    if (!name)
        return MJS_EXCEPTION;
    GLint l = glGetUniformLocation(p, name);
    if (l < 0 && !strchr(name, '[') && strlen(name) < 200) {
        // the array's name alone means its first element (GLES 2 §2.10.4); not every driver agrees
        char n0[208];
        snprintf(n0, sizeof n0, "%s[0]", name);
        l = glGetUniformLocation(p, n0);
    }
    free_name(ctx, name, owned);
    if (l < 0)
        return MJS_NULL;
    GlLoc *o = malloc(sizeof *o);
    if (!o)
        return mjs_throw_out_of_memory(ctx);
    o->loc = l;
    mjs_val v = mjs_new_object_class(ctx, g_loc_class, o);
    if (mjs_is_exception(v))
        free(o);
    return v;
}

static mjs_val active_info(mjs_ctx *ctx, mjs_val this_val, int argc, mjs_val *argv, int uniform)
{
    CTX;
    int bad;
    GLuint p = shader_arg(ctx, argv[0], K_PROGRAM, &bad);
    if (bad)
        return TYPE_ERR();
    char name[256] = "";
    GLsizei len = 0;
    GLint size = 0;
    GLenum type = 0;
    GlObj *po = mjs_get_opaque(argv[0], k_class_id[K_PROGRAM]);
    if (uniform && po && po->uni) {
        uint32_t i = U(ctx, argv[1]);
        if (i >= (uint32_t)po->nuni)
            return MJS_NULL;
        snprintf(name, sizeof name, "%s", po->uni[i].name);
        len = (GLsizei)strlen(name);
        size = po->uni[i].size;
        type = po->uni[i].type;
    } else if (uniform)
        glGetActiveUniform(p, U(ctx, argv[1]), sizeof name - 4, &len, &size, &type, name);
    else
        glGetActiveAttrib(p, U(ctx, argv[1]), sizeof name - 4, &len, &size, &type, name);
    if (!len)
        return MJS_NULL;
    // WebGL: array uniforms are reported as "name[0]" (some GL drivers leave the suffix out)
    if (uniform && size > 1 && name[len - 1] != ']')
        strcat(name, "[0]");
    mjs_val o = mjs_new_object_class(ctx, g_info_class, NULL);
    if (mjs_is_exception(o))
        return o;
    char *orig = rename_ids(name, strlen(name), 0);
    mjs_define_property_value_str(ctx, o, "name", mjs_new_string(ctx, orig ? orig : name));
    free(orig);
    mjs_define_property_value_str(ctx, o, "size", mjs_new_int32(ctx, size));
    mjs_define_property_value_str(ctx, o, "type", mjs_new_uint32(ctx, type));
    return o;
}
FN(getActiveAttrib) { return active_info(ctx, this_val, argc, argv, 0); }
FN(getActiveUniform) { return active_info(ctx, this_val, argc, argv, 1); }

FN(getShaderPrecisionFormat)
{
    CTX;
    GLint range[2] = {0, 0}, prec = 0;
    uint32_t type = U(ctx, argv[1]);
    if (promote_precision() && (type == GL_LOW_FLOAT || type == GL_MEDIUM_FLOAT))
        type = GL_HIGH_FLOAT;   // what the shader gets (shaderSource)
    if (promote_precision() && (type == GL_LOW_INT || type == GL_MEDIUM_INT))
        type = GL_HIGH_INT;
    glGetShaderPrecisionFormat(U(ctx, argv[0]), type, range, &prec);
    mjs_val o = mjs_new_object_class(ctx, g_prec_class, NULL);
    if (mjs_is_exception(o))
        return o;
    mjs_define_property_value_str(ctx, o, "rangeMin", mjs_new_int32(ctx, range[0]));
    mjs_define_property_value_str(ctx, o, "rangeMax", mjs_new_int32(ctx, range[1]));
    mjs_define_property_value_str(ctx, o, "precision", mjs_new_int32(ctx, prec));
    return o;
}

FN(getUniform)
{
    CTX;
    return MJS_NULL;   // not used by the measured games
}

FN(getVertexAttrib)
{
    CTX;
    return MJS_NULL;   // not used by the measured games
}

FN(getVertexAttribOffset)
{
    CTX;
    void *p = NULL;
    glGetVertexAttribPointerv(U(ctx, argv[0]), U(ctx, argv[1]), &p);
    return mjs_new_int64(ctx, (int64_t)(intptr_t)p);
}

// ------------------------------------------------------------------ uniforms
static inline int loc_arg(mjs_val v, GLint *loc)
{
    GlLoc *l = mjs_get_opaque(v, g_loc_class);
    if (!l)
        return -1;   // null location: the call is a no-op in WebGL
    *loc = l->loc;
    return 0;
}

#define UNIFORM_F(n, ...)                                      \
    FN(uniform##n##f)                                          \
    {                                                          \
        CTX;                                                   \
        GLint l;                                               \
        if (loc_arg(argv[0], &l))                              \
            return MJS_UNDEFINED;                               \
        glUniform##n##f(l, __VA_ARGS__);                       \
        gl_check("uniform" #n "f");                            \
        return MJS_UNDEFINED;                                   \
    }
#define UNIFORM_I(n, ...)                                      \
    FN(uniform##n##i)                                          \
    {                                                          \
        CTX;                                                   \
        GLint l;                                               \
        if (loc_arg(argv[0], &l))                              \
            return MJS_UNDEFINED;                               \
        glUniform##n##i(l, __VA_ARGS__);                       \
        gl_check("uniform" #n "i");                            \
        return MJS_UNDEFINED;                                   \
    }
#define AF(i) (GLfloat)F(ctx, argv[i])
#define AI(i) I(ctx, argv[i])
UNIFORM_F(1, AF(1))
UNIFORM_F(2, AF(1), AF(2))
UNIFORM_F(3, AF(1), AF(2), AF(3))
UNIFORM_F(4, AF(1), AF(2), AF(3), AF(4))
UNIFORM_I(1, AI(1))
UNIFORM_I(2, AI(1), AI(2))
UNIFORM_I(3, AI(1), AI(2), AI(3))
UNIFORM_I(4, AI(1), AI(2), AI(3), AI(4))

// Float32Array / Int32Array (direct) or a plain array (converted into *owned, which the caller
// frees: element getters may call uniform*v again, so no shared buffer). Returns the element
// count, -1 for a bad argument, -2 for an array too long for any uniform.
#define MAX_UNIFORM_ELEMS 65536
static int get_floats(mjs_ctx *ctx, mjs_val v, const GLfloat **out, void **owned)
{
    *owned = NULL;
    if (mjs_typed_array_type(v) == MJS_TA_FLOAT32) {
        uint8_t *p;
        size_t len;
        if (get_bytes(ctx, v, &p, &len))
            return -1;
        *out = (const GLfloat *)p;
        return (int)(len / 4);
    }
    int64_t n = 0;
    if (mjs_get_length(ctx, v, &n) || n < 0) {
        mjs_clear_exception(ctx);
        return -1;
    }
    if (n > MAX_UNIFORM_ELEMS)
        return -2;
    GLfloat *f = malloc((size_t)n * sizeof(GLfloat) + 4);
    if (!f)
        return -2;
    for (int64_t i = 0; i < n; i++) {
        mjs_val e = mjs_get_property_uint32(ctx, v, i);
        f[i] = (GLfloat)F(ctx, e);
        mjs_free(ctx, e);
    }
    *out = f;
    *owned = f;
    return (int)n;
}

static int get_ints(mjs_ctx *ctx, mjs_val v, const GLint **out, void **owned)
{
    *owned = NULL;
    if (mjs_typed_array_type(v) == MJS_TA_INT32) {
        uint8_t *p;
        size_t len;
        if (get_bytes(ctx, v, &p, &len))
            return -1;
        *out = (const GLint *)p;
        return (int)(len / 4);
    }
    int64_t n = 0;
    if (mjs_get_length(ctx, v, &n) || n < 0) {
        mjs_clear_exception(ctx);
        return -1;
    }
    if (n > MAX_UNIFORM_ELEMS)
        return -2;
    GLint *f = malloc((size_t)n * sizeof(GLint) + 4);
    if (!f)
        return -2;
    for (int64_t i = 0; i < n; i++) {
        mjs_val e = mjs_get_property_uint32(ctx, v, i);
        f[i] = I(ctx, e);
        mjs_free(ctx, e);
    }
    *out = f;
    *owned = f;
    return (int)n;
}

#define UNIFORM_FV(n)                                          \
    FN(uniform##n##fv)                                         \
    {                                                          \
        CTX;                                                   \
        GLint l;                                               \
        if (loc_arg(argv[0], &l))                              \
            return MJS_UNDEFINED;                               \
        const GLfloat *d;                                      \
        void *owned;                                           \
        int cnt = get_floats(ctx, argv[1], &d, &owned);        \
        if (cnt == -2)                                         \
            synth_error(c, GL_INVALID_VALUE);                  \
        if (cnt == -2)                                         \
            return MJS_UNDEFINED;                               \
        if (cnt < 0)                                           \
            return TYPE_ERR();                                 \
        if (cnt >= n)                                          \
            glUniform##n##fv(l, cnt / n, d);                   \
        free(owned);                                           \
        gl_check("uniform" #n "fv");                           \
        return MJS_UNDEFINED;                                   \
    }
#define UNIFORM_IV(n)                                          \
    FN(uniform##n##iv)                                         \
    {                                                          \
        CTX;                                                   \
        GLint l;                                               \
        if (loc_arg(argv[0], &l))                              \
            return MJS_UNDEFINED;                               \
        const GLint *d;                                        \
        void *owned;                                           \
        int cnt = get_ints(ctx, argv[1], &d, &owned);          \
        if (cnt == -2)                                         \
            synth_error(c, GL_INVALID_VALUE);                  \
        if (cnt == -2)                                         \
            return MJS_UNDEFINED;                               \
        if (cnt < 0)                                           \
            return TYPE_ERR();                                 \
        if (cnt >= n)                                          \
            glUniform##n##iv(l, cnt / n, d);                   \
        free(owned);                                           \
        gl_check("uniform" #n "iv");                           \
        return MJS_UNDEFINED;                                   \
    }
#define UNIFORM_MAT(n)                                         \
    FN(uniformMatrix##n##fv)                                   \
    {                                                          \
        CTX;                                                   \
        GLint l;                                               \
        if (loc_arg(argv[0], &l))                              \
            return MJS_UNDEFINED;                               \
        const GLfloat *d;                                      \
        void *owned;                                           \
        int cnt = get_floats(ctx, argv[2], &d, &owned);        \
        if (cnt == -2)                                         \
            synth_error(c, GL_INVALID_VALUE);                  \
        if (cnt == -2)                                         \
            return MJS_UNDEFINED;                               \
        if (cnt < 0)                                           \
            return TYPE_ERR();                                 \
        if (cnt >= n * n)                                      \
            glUniformMatrix##n##fv(l, cnt / (n * n), GL_FALSE, d); \
        free(owned);                                           \
        gl_check("uniformMatrix" #n "fv");                     \
        return MJS_UNDEFINED;                                   \
    }
UNIFORM_FV(1) UNIFORM_FV(2) UNIFORM_FV(3) UNIFORM_FV(4)
UNIFORM_IV(1) UNIFORM_IV(2) UNIFORM_IV(3) UNIFORM_IV(4)
UNIFORM_MAT(2) UNIFORM_MAT(3) UNIFORM_MAT(4)

#define VATTRIB_FV(n)                                          \
    FN(vertexAttrib##n##fv)                                    \
    {                                                          \
        CTX;                                                   \
        uint32_t index = U(ctx, argv[0]); /* before the array */ \
        const GLfloat *d;                                      \
        void *owned;                                           \
        int cnt = get_floats(ctx, argv[1], &d, &owned);        \
        if (cnt < n) {                                         \
            free(owned);                                       \
            if (cnt == -2)                                     \
                synth_error(c, GL_INVALID_VALUE);              \
            return cnt == -2 ? MJS_UNDEFINED : TYPE_ERR();     \
        }                                                      \
        glVertexAttrib##n##fv(index, d);                       \
        free(owned);                                           \
        return MJS_UNDEFINED;                                   \
    }
VATTRIB_FV(1) VATTRIB_FV(2) VATTRIB_FV(3) VATTRIB_FV(4)

// ------------------------------------------------------------------ textures
static mjs_val get_prop(mjs_ctx *ctx, mjs_val o, const char *name)
{
    return mjs_get_property_str(ctx, o, name);
}

static int get_int_prop(mjs_ctx *ctx, mjs_val o, const char *name)
{
    mjs_val v = get_prop(ctx, o, name);
    int r = mjs_is_undefined(v) || mjs_is_null(v) ? 0 : I(ctx, v);
    mjs_free(ctx, v);
    return r;
}

// Pixels of a DOM source, converted for upload (premultiplied if asked, flipped if asked).
// Returns a pointer valid until the next scratch use; NULL with *w,*h = 0 for an empty source.
static const uint8_t *source_pixels(mjs_ctx *ctx, WglCtx *c, mjs_val src, int *w, int *h)
{
    *w = *h = 0;
    if (!mjs_is_object(src))
        return NULL;
    const uint8_t *px = NULL;
    size_t len = 0;
    int premul_src = 0;
    mjs_val rgba = get_prop(ctx, src, "__rgba");
    mjs_val keep = MJS_UNDEFINED;
    if (mjs_is_object(rgba)) {
        *w = get_int_prop(ctx, src, "__w");
        *h = get_int_prop(ctx, src, "__h");
        mjs_val pm = get_prop(ctx, src, "__premul");
        premul_src = mjs_to_bool(ctx, pm) > 0;
        mjs_free(ctx, pm);
        uint8_t *p;
        keep = rgba;
        if (!get_bytes(ctx, rgba, &p, &len))
            px = p;
    } else {
        // the size first: its getters may run game code that frees the data
        mjs_val data = get_prop(ctx, src, "data");
        *w = get_int_prop(ctx, src, "naturalWidth");
        *h = get_int_prop(ctx, src, "naturalHeight");
        if (!*w || !*h) {
            *w = get_int_prop(ctx, src, "videoWidth");
            *h = get_int_prop(ctx, src, "videoHeight");
        }
        if (!*w || !*h) {
            *w = get_int_prop(ctx, src, "width");
            *h = get_int_prop(ctx, src, "height");
        }
        if (mjs_typed_array_type(data) >= 0) {
            uint8_t *p;
            if (!get_bytes(ctx, data, &p, &len)) {
                px = p;
                keep = mjs_dup(ctx, data);
            } else
                mjs_clear_exception(ctx);
        }
        mjs_free(ctx, data);
        mjs_free(ctx, rgba);
    }
    if (*w <= 0 || *h <= 0) {
        *w = *h = 0;
        mjs_free(ctx, keep);
        return NULL;
    }
    size_t n = (size_t)*w * (size_t)*h * 4;
    uint8_t *out = scratch(n);
    if (!out) {
        *w = *h = 0;
        mjs_free(ctx, keep);
        return NULL;
    }
    if (!px || len < n) {
        memset(out, 0, n);   // no pixels yet: transparent black
    } else if (c->premul && !premul_src) {
        for (size_t i = 0; i < n; i += 4) {
            unsigned a = px[i + 3];
            out[i] = (uint8_t)((px[i] * a + 127) / 255);
            out[i + 1] = (uint8_t)((px[i + 1] * a + 127) / 255);
            out[i + 2] = (uint8_t)((px[i + 2] * a + 127) / 255);
            out[i + 3] = (uint8_t)a;
        }
    } else if (!c->premul && premul_src) {
        for (size_t i = 0; i < n; i += 4) {
            unsigned a = px[i + 3];
            if (a == 0) {
                out[i] = out[i + 1] = out[i + 2] = 0;
            } else {
                unsigned r = (px[i] * 255 + a / 2) / a, g = (px[i + 1] * 255 + a / 2) / a, b = (px[i + 2] * 255 + a / 2) / a;
                out[i] = (uint8_t)(r > 255 ? 255 : r);
                out[i + 1] = (uint8_t)(g > 255 ? 255 : g);
                out[i + 2] = (uint8_t)(b > 255 ? 255 : b);
            }
            out[i + 3] = (uint8_t)a;
        }
    } else {
        memcpy(out, px, n);
    }
    mjs_free(ctx, keep);
    if (c->flip_y) {
        size_t row = (size_t)*w * 4;
        uint8_t tmp[4096 * 4];
        for (int y = 0; y < *h / 2 && row <= sizeof tmp; y++) {
            uint8_t *a = out + (size_t)y * row, *b = out + (size_t)(*h - 1 - y) * row;
            memcpy(tmp, a, row);
            memcpy(a, b, row);
            memcpy(b, tmp, row);
        }
    }
    return out;
}

// Raw ArrayBufferView data: premultiplied/flipped as the pixel store asks (RGBA/UNSIGNED_BYTE).
static const uint8_t *view_pixels(mjs_ctx *ctx, WglCtx *c, mjs_val view, int w, int h, uint32_t fmt,
                                  uint32_t type, int *bad)
{
    *bad = 0;
    if (mjs_is_null(view) || mjs_is_undefined(view))
        return NULL;
    uint8_t *p;
    size_t len;
    if (get_bytes(ctx, view, &p, &len)) {
        if (mjs_is_object(view)) {   // a detached view
            mjs_clear_exception(ctx);
            *bad = 2;
        } else
            *bad = 1;
        return NULL;
    }
    // what GL reads: never more than the view holds (WebGL: INVALID_OPERATION, nothing uploaded)
    uint64_t need = image_bytes(w, h, fmt, type, GL_UNPACK_ALIGNMENT);
    if (!need || need > len) {
        *bad = 2;
        return NULL;
    }
    if (!(c->premul || c->flip_y) || fmt != GL_RGBA || type != GL_UNSIGNED_BYTE || !w || !h)
        return p;
    // the copy keeps the view's layout (rows padded to the unpack alignment), as GL reads it
    size_t row = (size_t)w * 4, stride = h > 1 ? ((size_t)need - row) / (size_t)(h - 1) : row;
    uint8_t *out = scratch((size_t)need);
    if (!out) {
        *bad = 2;
        return NULL;
    }
    memcpy(out, p, (size_t)need);
    if (c->premul)
        for (int y = 0; y < h; y++)
            for (uint8_t *q = out + (size_t)y * stride, *e = q + row; q < e; q += 4) {
                unsigned a = q[3];
                q[0] = (uint8_t)((q[0] * a + 127) / 255);
                q[1] = (uint8_t)((q[1] * a + 127) / 255);
                q[2] = (uint8_t)((q[2] * a + 127) / 255);
            }
    if (c->flip_y) {
        uint8_t tmp[4096 * 4];
        for (int y = 0; y < h / 2 && row <= sizeof tmp; y++) {
            uint8_t *a = out + (size_t)y * stride, *b = out + (size_t)(h - 1 - y) * stride;
            memcpy(tmp, a, row);
            memcpy(a, b, row);
            memcpy(b, tmp, row);
        }
    }
    return out;
}

static int g_warned_format;

// bytes of a w x h upload in format fmt/type (for the counters)
static uint64_t upload_bytes(int32_t w, int32_t h, uint32_t fmt, uint32_t type)
{
    if (w <= 0 || h <= 0)
        return 0;
    uint64_t bpp = fmt == GL_RGBA ? 4 : fmt == GL_RGB ? 3 : fmt == GL_LUMINANCE_ALPHA ? 2 : 1;
    if (type == GL_FLOAT)
        bpp *= 4;
    else if (type != GL_UNSIGNED_BYTE)
        bpp = 2;   // packed 16-bit formats
    return (uint64_t)w * (uint64_t)h * bpp;
}

// MVMZ_UPLOAD_LOG: which element an upload came from (an image's file, or a canvas and its size)
static void log_upload(mjs_ctx *ctx, const char *how, mjs_val src, int w, int h)
{
    double kb = (double)w * h * 4 / 1024;
    if (g_upload_log_kb <= 0 || kb < g_upload_log_kb)
        return;
    mjs_val v = mjs_get_property_str(ctx, src, "src");
    const char *s = mjs_is_string(v) ? mjs_to_cstring(ctx, v) : NULL;
    const char *name = s ? strrchr(s, '/') : NULL;
    mvmz_log("webgl: %s %dx%d (%.0f KB) from %s", how, w, h, kb, s ? (name ? name + 1 : s) : "a canvas");
    if (s)
        mjs_free_cstring(ctx, s);
    mjs_free(ctx, v);
}

void mvmz_webgl_set_upload_log(double kb)
{
    g_upload_log_kb = kb;
}

// After a glTexImage2D: records the bound 2D texture's new level-0 size; on GL_OUT_OF_MEMORY asks
// the runtime to collect JS garbage (dead textures go) and says whether to retry once.
static int tex_uploaded(mjs_ctx *ctx, WglCtx *c, uint32_t target, int32_t level, size_t bytes, int retried)
{
    GLenum e = glGetError();
    if (e == GL_OUT_OF_MEMORY) {
        mvmz_webgl_stats.tex_oom++;
        mvmz_log("webgl: texImage2D of %.1f MB out of GL memory (%s), textures live %.1f MB in %u", bytes / 1048576.0,
                 retried ? "after a collection: giving up" : "collecting JS garbage, then once more",
                 mvmz_webgl_stats.tex_live / 1048576.0, mvmz_webgl_stats.tex_live_n);
        if (!retried && g_oom_handler) {
            g_oom_handler();
            dead_flush();
            mvmz_log("webgl: after the collection textures live %.1f MB in %u", mvmz_webgl_stats.tex_live / 1048576.0,
                     mvmz_webgl_stats.tex_live_n);
            return 1;
        }
        return 0;
    }
    if (e != GL_NO_ERROR)
        g_pending_error = e;   // reported by the frame's check, as before
    if (target != GL_TEXTURE_2D || level != 0)
        return 0;
    GlObj *o = mjs_is_object(c->tex2d[c->unit]) ? mjs_get_opaque(c->tex2d[c->unit], k_class_id[K_TEXTURE]) : NULL;
    if (!o || o->deleted)
        return 0;
    if (!o->tex_bytes && bytes)
        mvmz_webgl_stats.tex_live_n++;
    else if (o->tex_bytes && !bytes)
        mvmz_webgl_stats.tex_live_n--;
    mvmz_webgl_stats.tex_live += bytes - o->tex_bytes;
    o->tex_bytes = bytes;
    mjs_set_extra_memory(ctx, c->tex2d[c->unit], bytes);   // for the JS collector (mvmz_js.h)
    return 0;
}

FN(texImage2D)
{
    CTX;
    uint32_t target = U(ctx, argv[0]);
    int32_t level = I(ctx, argv[1]);
    uint32_t ifmt = U(ctx, argv[2]);
    if (argc >= 9) {
        int32_t w = I(ctx, argv[3]), h = I(ctx, argv[4]), border = I(ctx, argv[5]);
        uint32_t fmt = U(ctx, argv[6]), type = U(ctx, argv[7]);
        int bad;
        const uint8_t *px = view_pixels(ctx, c, argv[8], w, h, fmt, type, &bad);
        if (bad == 2) {
            synth_error(c, GL_INVALID_OPERATION);
            return MJS_UNDEFINED;
        }
        if (bad)
            return TYPE_ERR();
        if (!px && w > 0 && h > 0) {
            // WebGL: a null source means zero-filled texels, not undefined ones (as many bytes as GL
            // reads, rows padded to the unpack alignment)
            size_t n = (size_t)image_bytes(w, h, fmt, type, GL_UNPACK_ALIGNMENT);
            uint8_t *z = n ? scratch(n) : NULL;
            if (z) {
                memset(z, 0, n);
                px = z;
            }
        }
        for (int retried = 0;; retried = 1) {
            TIMED(glTexImage2D(target, level, (GLint)ifmt, w, h, border, fmt, type, px));
            if (!tex_uploaded(ctx, c, target, level, w > 0 && h > 0 ? upload_bytes(w, h, fmt, type) : 0, retried))
                break;
        }
        if (px) {
            mvmz_webgl_stats.upload_px += (uint64_t)w * (uint64_t)h;
            mvmz_webgl_stats.tex_bytes += upload_bytes(w, h, fmt, type);
        }
        return MJS_UNDEFINED;
    }
    uint32_t fmt = U(ctx, argv[3]), type = U(ctx, argv[4]);
    if ((fmt != GL_RGBA || type != GL_UNSIGNED_BYTE) && !g_warned_format) {
        g_warned_format = 1;
        mvmz_log("webgl: texImage2D from an element with format 0x%x type 0x%x: uploading RGBA", fmt, type);
    }
    int w, h;
    const uint8_t *px = source_pixels(ctx, c, argv[5], &w, &h);
    log_upload(ctx, "texImage2D", argv[5], w, h);
    for (int retried = 0;; retried = 1) {
        TIMED(glTexImage2D(target, level, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, px));
        if (!tex_uploaded(ctx, c, target, level, w > 0 && h > 0 ? upload_bytes(w, h, GL_RGBA, GL_UNSIGNED_BYTE) : 0,
                          retried))
            break;
    }
    mvmz_webgl_stats.upload_px += (uint64_t)w * (uint64_t)h;
    mvmz_webgl_stats.tex_bytes += upload_bytes(w, h, GL_RGBA, GL_UNSIGNED_BYTE);
    return MJS_UNDEFINED;
}

FN(texSubImage2D)
{
    CTX;
    uint32_t target = U(ctx, argv[0]);
    int32_t level = I(ctx, argv[1]), x = I(ctx, argv[2]), y = I(ctx, argv[3]);
    if (argc >= 9) {
        int32_t w = I(ctx, argv[4]), h = I(ctx, argv[5]);
        uint32_t fmt = U(ctx, argv[6]), type = U(ctx, argv[7]);
        int bad;
        const uint8_t *px = view_pixels(ctx, c, argv[8], w, h, fmt, type, &bad);
        if (bad == 2) {
            synth_error(c, GL_INVALID_OPERATION);
            return MJS_UNDEFINED;
        }
        if (bad || !px)
            return TYPE_ERR();
        TIMED(glTexSubImage2D(target, level, x, y, w, h, fmt, type, px));
        mvmz_webgl_stats.upload_px += (uint64_t)w * (uint64_t)h;
        mvmz_webgl_stats.tex_bytes += upload_bytes(w, h, fmt, type);
        return MJS_UNDEFINED;
    }
    int w, h;
    const uint8_t *px = source_pixels(ctx, c, argv[6], &w, &h);
    if (px) {
        log_upload(ctx, "texSubImage2D", argv[6], w, h);
        TIMED(glTexSubImage2D(target, level, x, y, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px));
        mvmz_webgl_stats.tex_bytes += upload_bytes(w, h, GL_RGBA, GL_UNSIGNED_BYTE);
    }
    mvmz_webgl_stats.upload_px += (uint64_t)w * (uint64_t)h;
    return MJS_UNDEFINED;
}

FN(compressedTexImage2D)
{
    CTX;
    return MJS_UNDEFINED;   // no compressed formats are advertised
}

FN(readPixels)
{
    CTX;
    // the numbers first: converting them may run game code that frees the destination
    int32_t x = I(ctx, argv[0]), y = I(ctx, argv[1]), w = I(ctx, argv[2]), h = I(ctx, argv[3]);
    uint32_t fmt = U(ctx, argv[4]), type = U(ctx, argv[5]);
    uint8_t *p;
    size_t len;
    if (get_bytes(ctx, argv[6], &p, &len)) {
        if (mjs_is_object(argv[6])) {   // a detached view: nothing to write into
            mjs_clear_exception(ctx);
            synth_error(c, GL_INVALID_OPERATION);
            return MJS_UNDEFINED;
        }
        return TYPE_ERR();
    }
    if (w < 0 || h < 0) {
        synth_error(c, GL_INVALID_VALUE);
        return MJS_UNDEFINED;
    }
    // WebGL 1 reads RGBA/UNSIGNED_BYTE (the one other pair GL may offer is not used by games)
    uint64_t need = fmt == GL_RGBA && type == GL_UNSIGNED_BYTE ? image_bytes(w, h, fmt, type, GL_PACK_ALIGNMENT) : 0;
    if (!need || need > len) {
        synth_error(c, GL_INVALID_OPERATION);
        return MJS_UNDEFINED;
    }
    if (w && h)
        glReadPixels(x, y, w, h, fmt, type, p);
    return MJS_UNDEFINED;
}

// ------------------------------------------------------------------ queries
static mjs_val typed_from(mjs_ctx *ctx, int t, const void *data, size_t bytes)
{
    return mjs_new_typed_array_copy(ctx, t, data, bytes);
}

FN(getParameter)
{
    CTX;
    uint32_t p = U(ctx, argv[0]);
    switch (p) {
    case GL_BLEND: case GL_CULL_FACE: case GL_DEPTH_TEST: case GL_DEPTH_WRITEMASK: case GL_DITHER:
    case GL_POLYGON_OFFSET_FILL: case GL_SAMPLE_ALPHA_TO_COVERAGE: case GL_SAMPLE_COVERAGE:
    case GL_SAMPLE_COVERAGE_INVERT: case GL_SCISSOR_TEST: case GL_STENCIL_TEST: {
        GLboolean b = 0;
        glGetBooleanv(p, &b);
        return mjs_new_bool(ctx, b);
    }
    case GL_COLOR_WRITEMASK: {
        GLboolean b[4] = {0};
        glGetBooleanv(p, b);
        mjs_val a = mjs_new_array(ctx);
        for (int i = 0; i < 4; i++)
            mjs_set_property_uint32(ctx, a, (uint32_t)i, mjs_new_bool(ctx, b[i]));
        return a;
    }
    case GL_DEPTH_CLEAR_VALUE: case GL_LINE_WIDTH: case GL_POLYGON_OFFSET_FACTOR: case GL_POLYGON_OFFSET_UNITS:
    case GL_SAMPLE_COVERAGE_VALUE: {
        GLfloat f = 0;
        glGetFloatv(p, &f);
        return mjs_new_float64(ctx, f);
    }
    case GL_ALIASED_LINE_WIDTH_RANGE: case GL_ALIASED_POINT_SIZE_RANGE: case GL_DEPTH_RANGE: {
        GLfloat f[2] = {0, 0};
        glGetFloatv(p, f);
        return typed_from(ctx, MJS_TA_FLOAT32, f, sizeof f);
    }
    case GL_BLEND_COLOR: case GL_COLOR_CLEAR_VALUE: {
        GLfloat f[4] = {0};
        glGetFloatv(p, f);
        return typed_from(ctx, MJS_TA_FLOAT32, f, sizeof f);
    }
    case GL_MAX_VIEWPORT_DIMS: {
        GLint v[2] = {0, 0};
        glGetIntegerv(p, v);
        return typed_from(ctx, MJS_TA_INT32, v, sizeof v);
    }
    case GL_SCISSOR_BOX: case GL_VIEWPORT: {
        GLint v[4] = {0};
        glGetIntegerv(p, v);
        return typed_from(ctx, MJS_TA_INT32, v, sizeof v);
    }
    case GL_COMPRESSED_TEXTURE_FORMATS:
        return typed_from(ctx, MJS_TA_UINT32, "", 0);
    case GL_VENDOR: return mjs_new_string(ctx, "mvmz-ps4");
    case GL_RENDERER: return mjs_new_string(ctx, "mvmz-ps4 WebGL");
    case GL_VERSION: {
        char s[256];
        snprintf(s, sizeof s, "WebGL 1.0 (%s)", (const char *)glGetString(GL_VERSION));
        return mjs_new_string(ctx, s);
    }
    case GL_SHADING_LANGUAGE_VERSION: {
        char s[256];
        snprintf(s, sizeof s, "WebGL GLSL ES 1.0 (%s)", (const char *)glGetString(GL_SHADING_LANGUAGE_VERSION));
        return mjs_new_string(ctx, s);
    }
    case GL_ARRAY_BUFFER_BINDING: return mjs_dup(ctx, c->array_buf);
    case GL_ELEMENT_ARRAY_BUFFER_BINDING: return mjs_dup(ctx, c->elem_buf);
    case GL_CURRENT_PROGRAM: return mjs_dup(ctx, c->program);
    case GL_FRAMEBUFFER_BINDING: return mjs_dup(ctx, c->fb);
    case GL_RENDERBUFFER_BINDING: return mjs_dup(ctx, c->rb);
    case GL_TEXTURE_BINDING_2D: return mjs_dup(ctx, c->tex2d[c->unit]);
    case GL_TEXTURE_BINDING_CUBE_MAP: return mjs_dup(ctx, c->cube[c->unit]);
    case GL_VERTEX_ARRAY_BINDING_OES: return mjs_dup(ctx, c->vao);
    case WEBGL_UNPACK_FLIP_Y: return mjs_new_bool(ctx, c->flip_y);
    case WEBGL_UNPACK_PREMULTIPLY_ALPHA: return mjs_new_bool(ctx, c->premul);
    case WEBGL_UNPACK_COLORSPACE_CONVERSION: return mjs_new_int32(ctx, c->colorspace);
    default: {
        GLint v = 0;
        glGetIntegerv(p, &v);
        return mjs_new_int32(ctx, v);
    }
    }
}

FN(getContextAttributes)
{
    CTX;
    mjs_val o = mjs_new_object(ctx);
    mjs_set_property_str(ctx, o, "alpha", mjs_new_bool(ctx, c->attr_alpha));
    mjs_set_property_str(ctx, o, "antialias", MJS_FALSE);
    mjs_set_property_str(ctx, o, "depth", mjs_new_bool(ctx, g_has_packed_ds));
    mjs_set_property_str(ctx, o, "stencil", MJS_TRUE);
    mjs_set_property_str(ctx, o, "premultipliedAlpha", mjs_new_bool(ctx, c->attr_premul));
    mjs_set_property_str(ctx, o, "preserveDrawingBuffer", mjs_new_bool(ctx, c->attr_preserve));
    mjs_set_property_str(ctx, o, "failIfMajorPerformanceCaveat", mjs_new_bool(ctx, c->attr_fail_caveat));
    mjs_set_property_str(ctx, o, "powerPreference", mjs_new_string(ctx, "default"));
    mjs_set_property_str(ctx, o, "desynchronized", MJS_FALSE);
    return o;
}

// ------------------------------------------------------------------ extensions
enum { E_LOSE, E_VAO, E_UINT, E_DERIV, E_MINMAX, E_COUNT };
static const char *const k_ext[E_COUNT] = {"WEBGL_lose_context", "OES_vertex_array_object", "OES_element_index_uint",
                                           "OES_standard_derivatives", "EXT_blend_minmax"};

static int ext_available(int i)
{
    switch (i) {
    case E_LOSE: return 1;
    case E_VAO: return g_has_vao;
    case E_UINT: return g_has_uint;
    case E_DERIV: return g_has_deriv;
    case E_MINMAX: return g_has_minmax;
    }
    return 0;
}

static mjs_val ext_fn(mjs_ctx *ctx, mjs_val this_val, int argc, mjs_val *argv, int magic, mjs_val *data)
{
    WglCtx *c = get_ctx(ctx, data[0]);
    if (!c)
        return MJS_EXCEPTION;
    switch (magic) {
    case 0: c->lost = 1; return MJS_UNDEFINED;     // loseContext
    case 1: c->lost = 0; return MJS_UNDEFINED;     // restoreContext
    case 2: {                                     // createVertexArrayOES
        GLuint n = 0;
        p_glGenVertexArraysOES(1, &n);
        return new_obj(ctx, K_VAO, n);
    }
    case 3:                                       // deleteVertexArrayOES
        return delete_obj(ctx, data[0], argv[0], K_VAO);
    case 4:                                       // isVertexArrayOES
        return is_obj(ctx, data[0], argv[0], K_VAO);
    case 5: {                                     // bindVertexArrayOES
        GLuint n;
        if (obj_arg(ctx, argv[0], K_VAO, &n))
            return TYPE_ERR();
        p_glBindVertexArrayOES(n);
        set_shadow(ctx, data[0], &c->vao, argv[0]);
        // the element array binding belongs to the VAO
        set_shadow(ctx, data[0], &c->elem_buf, MJS_NULL);
        return MJS_UNDEFINED;
    }
    }
    return MJS_UNDEFINED;
}

static void ext_add_fn(mjs_ctx *ctx, mjs_val obj, mjs_val glctx, const char *name, int len, int magic)
{
    mjs_val d = mjs_dup(ctx, glctx);
    mjs_set_property_str(ctx, obj, name, mjs_new_function_data(ctx, ext_fn, name, len, magic, 1, &d));
    mjs_free(ctx, d);
}

FN(getExtension)
{
    CTX;
    const char *name = mjs_to_cstring(ctx, argv[0]);
    if (!name)
        return MJS_EXCEPTION;
    int i = 0;
    for (; i < E_COUNT; i++)
        if (!strcmp(name, k_ext[i]))
            break;
    mjs_free_cstring(ctx, name);
    if (i == E_COUNT || !ext_available(i))
        return MJS_NULL;
    if (mjs_is_object(c->ext[i]))
        return mjs_dup(ctx, c->ext[i]);
    mjs_val o = mjs_new_object(ctx);
    switch (i) {
    case E_LOSE:
        ext_add_fn(ctx, o, this_val, "loseContext", 0, 0);
        ext_add_fn(ctx, o, this_val, "restoreContext", 0, 1);
        break;
    case E_VAO:
        mjs_set_property_str(ctx, o, "VERTEX_ARRAY_BINDING_OES", mjs_new_int32(ctx, GL_VERTEX_ARRAY_BINDING_OES));
        ext_add_fn(ctx, o, this_val, "createVertexArrayOES", 0, 2);
        ext_add_fn(ctx, o, this_val, "deleteVertexArrayOES", 1, 3);
        ext_add_fn(ctx, o, this_val, "isVertexArrayOES", 1, 4);
        ext_add_fn(ctx, o, this_val, "bindVertexArrayOES", 1, 5);
        break;
    case E_DERIV:
        mjs_set_property_str(ctx, o, "FRAGMENT_SHADER_DERIVATIVE_HINT_OES", mjs_new_int32(ctx, 0x8B8B));
        break;
    case E_MINMAX:
        mjs_set_property_str(ctx, o, "MIN_EXT", mjs_new_int32(ctx, 0x8007));
        mjs_set_property_str(ctx, o, "MAX_EXT", mjs_new_int32(ctx, 0x8008));
        break;
    }
    mjs_ref_set(ctx, this_val, &c->ext[i], o);
    return o;
}

FN(getSupportedExtensions)
{
    CTX;
    mjs_val a = mjs_new_array(ctx);
    uint32_t n = 0;
    for (int i = 0; i < E_COUNT; i++)
        if (ext_available(i))
            mjs_set_property_uint32(ctx, a, n++, mjs_new_string(ctx, k_ext[i]));
    return a;
}

// ------------------------------------------------------------------ properties, constructor
static mjs_val get_canvas(mjs_ctx *ctx, mjs_val this_val, int argc, mjs_val *argv)
{
    WglCtx *c = mjs_get_opaque2(ctx, this_val, g_ctx_class);
    return c ? mjs_dup(ctx, c->canvas) : MJS_EXCEPTION;
}

static mjs_val get_dbw(mjs_ctx *ctx, mjs_val this_val, int argc, mjs_val *argv)
{
    WglCtx *c = mjs_get_opaque2(ctx, this_val, g_ctx_class);
    if (!c)
        return MJS_EXCEPTION;
    int w, h;
    canvas_size(ctx, c, &w, &h);
    return mjs_new_int32(ctx, w);
}

static mjs_val get_dbh(mjs_ctx *ctx, mjs_val this_val, int argc, mjs_val *argv)
{
    WglCtx *c = mjs_get_opaque2(ctx, this_val, g_ctx_class);
    if (!c)
        return MJS_EXCEPTION;
    int w, h;
    canvas_size(ctx, c, &w, &h);
    return mjs_new_int32(ctx, h);
}

static int attr_bool(mjs_ctx *ctx, mjs_val attrs, const char *name, int def)
{
    if (!mjs_is_object(attrs))
        return def;
    mjs_val v = mjs_get_property_str(ctx, attrs, name);
    int r = mjs_is_undefined(v) ? def : mjs_to_bool(ctx, v) > 0;
    mjs_free(ctx, v);
    return r;
}

// new WebGLRenderingContext(canvas, attrs): called by the DOM layer's canvas.getContext('webgl')
static mjs_val ctx_constructor(mjs_ctx *ctx, mjs_val new_target, int argc, mjs_val *argv)
{
    mjs_val proto = mjs_get_property_str(ctx, new_target, "prototype");
    if (mjs_is_exception(proto))
        return proto;
    WglCtx *c = calloc(1, sizeof *c);
    if (!c) {
        mjs_free(ctx, proto);
        return mjs_throw_out_of_memory(ctx);
    }
    mjs_val obj = mjs_new_object_proto_class(ctx, proto, g_ctx_class, c);
    mjs_free(ctx, proto);
    if (mjs_is_exception(obj)) {
        free(c);
        return obj;
    }
#define INITV(f) mjs_ref_init(&c->f);
    CTX_VALUES(INITV)
#undef INITV
    for (int i = 0; i < 8; i++)
        mjs_ref_init(&c->ext[i]);
    for (int i = 0; i < MAX_UNITS; i++) {
        mjs_ref_init(&c->tex2d[i]);
        mjs_ref_init(&c->cube[i]);
    }
    if (argc > 0)
        mjs_ref_set(ctx, obj, &c->canvas, argv[0]);
    c->colorspace = WEBGL_BROWSER_DEFAULT;
    mjs_val attrs = argc > 1 ? argv[1] : MJS_UNDEFINED;
    c->attr_alpha = attr_bool(ctx, attrs, "alpha", 1);
    c->attr_premul = attr_bool(ctx, attrs, "premultipliedAlpha", 1);
    c->attr_preserve = attr_bool(ctx, attrs, "preserveDrawingBuffer", 0);
    c->attr_fail_caveat = attr_bool(ctx, attrs, "failIfMajorPerformanceCaveat", 0);
    return obj;
}

static const mjs_fn_entry k_ctx_getters[] = {
    {"canvas", get_canvas, 0},
    {"drawingBufferWidth", get_dbw, 0},
    {"drawingBufferHeight", get_dbh, 0},
};
#define M(name, len) {#name, wgl_##name, len}
static const mjs_fn_entry k_ctx_proto[] = {
    M(activeTexture, 1), M(attachShader, 2), M(bindAttribLocation, 3), M(bindBuffer, 2),
    M(bindFramebuffer, 2), M(bindRenderbuffer, 2), M(bindTexture, 2), M(blendColor, 4),
    M(blendEquation, 1), M(blendEquationSeparate, 2), M(blendFunc, 2), M(blendFuncSeparate, 4),
    M(bufferData, 3), M(bufferSubData, 3), M(checkFramebufferStatus, 1), M(clear, 1), M(clearColor, 4),
    M(clearDepth, 1), M(clearStencil, 1), M(colorMask, 4), M(compileShader, 1), M(compressedTexImage2D, 7),
    M(copyTexImage2D, 8), M(copyTexSubImage2D, 8), M(createBuffer, 0), M(createFramebuffer, 0),
    M(createProgram, 0), M(createRenderbuffer, 0), M(createShader, 1), M(createTexture, 0), M(cullFace, 1),
    M(deleteBuffer, 1), M(deleteFramebuffer, 1), M(deleteProgram, 1), M(deleteRenderbuffer, 1),
    M(deleteShader, 1), M(deleteTexture, 1), M(depthFunc, 1), M(depthMask, 1), M(depthRange, 2),
    M(detachShader, 2), M(disable, 1), M(disableVertexAttribArray, 1), M(drawArrays, 3), M(drawElements, 4),
    M(enable, 1), M(enableVertexAttribArray, 1), M(finish, 0), M(flush, 0), M(framebufferRenderbuffer, 4),
    M(framebufferTexture2D, 5), M(frontFace, 1), M(generateMipmap, 1), M(getActiveAttrib, 2),
    M(getActiveUniform, 2), M(getAttachedShaders, 1), M(getAttribLocation, 2), M(getBufferParameter, 2),
    M(getContextAttributes, 0), M(getError, 0), M(getExtension, 1), M(getFramebufferAttachmentParameter, 3),
    M(getParameter, 1), M(getProgramInfoLog, 1), M(getProgramParameter, 2), M(getRenderbufferParameter, 2),
    M(getShaderInfoLog, 1), M(getShaderParameter, 2), M(getShaderPrecisionFormat, 2), M(getShaderSource, 1),
    M(getSupportedExtensions, 0), M(getTexParameter, 2), M(getUniform, 2), M(getUniformLocation, 2),
    M(getVertexAttrib, 2), M(getVertexAttribOffset, 2), M(hint, 2), M(isBuffer, 1), M(isContextLost, 0),
    M(isEnabled, 1), M(isFramebuffer, 1), M(isProgram, 1), M(isRenderbuffer, 1), M(isShader, 1),
    M(isTexture, 1), M(lineWidth, 1), M(linkProgram, 1), M(pixelStorei, 2), M(polygonOffset, 2),
    M(readPixels, 7), M(renderbufferStorage, 4), M(sampleCoverage, 2), M(scissor, 4), M(shaderSource, 2),
    M(stencilFunc, 3), M(stencilFuncSeparate, 4), M(stencilMask, 1), M(stencilMaskSeparate, 2),
    M(stencilOp, 3), M(stencilOpSeparate, 4), M(texImage2D, 6), M(texParameterf, 3), M(texParameteri, 3),
    M(texSubImage2D, 7), M(uniform1f, 2), M(uniform1fv, 2), M(uniform1i, 2), M(uniform1iv, 2),
    M(uniform2f, 3), M(uniform2fv, 2), M(uniform2i, 3), M(uniform2iv, 2), M(uniform3f, 4), M(uniform3fv, 2),
    M(uniform3i, 4), M(uniform3iv, 2), M(uniform4f, 5), M(uniform4fv, 2), M(uniform4i, 5), M(uniform4iv, 2),
    M(uniformMatrix2fv, 3), M(uniformMatrix3fv, 3), M(uniformMatrix4fv, 3), M(useProgram, 1),
    M(validateProgram, 1), M(vertexAttrib1f, 2), M(vertexAttrib1fv, 2), M(vertexAttrib2f, 3),
    M(vertexAttrib2fv, 2), M(vertexAttrib3f, 4), M(vertexAttrib3fv, 2), M(vertexAttrib4f, 5),
    M(vertexAttrib4fv, 2), M(vertexAttribPointer, 6), M(viewport, 4),
};
#undef M

static mjs_val illegal_constructor(mjs_ctx *ctx, mjs_val new_target, int argc, mjs_val *argv)
{
    return mjs_throw_type_error(ctx, "Illegal constructor");
}

// MVMZ_GL_TRACE: data[0] = the method, data[1] = its name
static mjs_val trace_call(mjs_ctx *ctx, mjs_val this_val, int argc, mjs_val *argv, int magic,
                          mjs_val *data)
{
    double t0 = mvmz_mono_ms();
    mjs_val r = mjs_call(ctx, data[0], this_val, argc, argv);
    double dt = mvmz_mono_ms() - t0;
    const char *name = mjs_to_cstring(ctx, data[1]);
    if (name && strcmp(name, "getError")) {
        GLenum e = glGetError();
        if (e != GL_NO_ERROR && g_trace_err_logged < 60) {
            g_trace_err_logged++;
            char args[160];   // numbers (GL enums in hex), else the kind of value
            size_t o = 0;
            args[0] = 0;
            for (int i = 0; i < argc && i < 6 && o < sizeof args - 24; i++) {
                double d = 0;
                const char *sep = i ? ", " : "";
                if (mjs_is_number(argv[i]) && !mjs_to_float64(ctx, &d, argv[i])) {
                    if (d >= 0x100 && d < 0x10000 && d == (int)d)
                        o += (size_t)snprintf(args + o, sizeof args - o, "%s0x%x", sep, (unsigned)d);
                    else
                        o += (size_t)snprintf(args + o, sizeof args - o, "%s%g", sep, d);
                } else
                    o += (size_t)snprintf(args + o, sizeof args - o, "%s%s", sep,
                                          mjs_is_null(argv[i]) ? "null" : mjs_is_object(argv[i]) ? "object" : "other");
            }
            mvmz_log("webgl trace: GL error 0x%04x after %s(%s) (draw %llu)", e, name, args,
                     (unsigned long long)g_draw_serial);
        }
    }
    if (dt > g_gl_trace_ms && g_trace_slow_logged < 300) {
        g_trace_slow_logged++;
        mvmz_log("webgl trace: %s took %.2f ms (draw %llu)", name ? name : "?", dt,
                 (unsigned long long)g_draw_serial);
    }
    mjs_free_cstring(ctx, name);
    return r;
}

// MVMZ_GL_TIME: data[0] = the method (benchmarks: render time minus GL time = JS time)
static mjs_val time_call(mjs_ctx *ctx, mjs_val this_val, int argc, mjs_val *argv, int magic,
                         mjs_val *data)
{
    double t0 = mvmz_mono_ms();
    mjs_val r = mjs_call(ctx, data[0], this_val, argc, argv);
    g_gl_time_ms += mvmz_mono_ms() - t0;
    g_gl_time_calls++;
    return r;
}

static int g_gl_time_forced;
void mvmz_webgl_set_time(int on)
{
    g_gl_time_forced = on;
}

double mvmz_webgl_time(unsigned long *calls)
{
    if (calls)
        *calls = g_gl_time_calls;
    return g_gl_time_ms;
}

static void time_wrap(mjs_ctx *ctx, mjs_val proto, const mjs_fn_entry *list, int nlist)
{
    for (int i = 0; i < nlist; i++) {
        mjs_val m = mjs_get_property_str(ctx, proto, list[i].name);
        mjs_val w = mjs_new_function_data(ctx, time_call, list[i].name, list[i].length, 0, 1, &m);
        mjs_free(ctx, m);
        mjs_set_property_str(ctx, proto, list[i].name, w);
    }
    mvmz_log("webgl: timing every method (MVMZ_GL_TIME)");
}

static void trace_wrap(mjs_ctx *ctx, mjs_val proto, const mjs_fn_entry *list, int nlist)
{
    int n = 0;
    for (int i = 0; i < nlist; i++) {
        mjs_val data[2] = {mjs_get_property_str(ctx, proto, list[i].name), mjs_new_string(ctx, list[i].name)};
        mjs_val w = mjs_new_function_data(ctx, trace_call, list[i].name, list[i].length, 0, 2, data);
        mjs_free(ctx, data[0]);
        mjs_free(ctx, data[1]);
        mjs_set_property_str(ctx, proto, list[i].name, w);
        n++;
    }
    mvmz_log("webgl: trace on (%d methods, slow > %.1f ms)", n, g_gl_trace_ms);
}

// A global constructor function for class id with its prototype (instanceof works).
static void define_class(mjs_ctx *ctx, const char *name, mjs_class_id id, mjs_fn *ctor, const mjs_fn_entry *list,
                         int nlist, const mjs_fn_entry *getters, int ngetters)
{
    mjs_val proto = mjs_define_class(ctx, name, id, ctor, ctor == ctx_constructor ? 2 : 0, list, nlist, getters, ngetters);
    if (list && id == g_ctx_class && g_gl_trace_ms > 0)
        trace_wrap(ctx, proto, list, nlist);
    else if (list && id == g_ctx_class && g_gl_time)
        time_wrap(ctx, proto, list, nlist);
    mjs_free(ctx, proto);
}

int mvmz_webgl_init(mjs_ctx *ctx)
{
    dead_flush();   // left by an earlier runtime
    for (int k = 0; k < K_COUNT; k++)
        mjs_class_register(ctx, &k_class_id[k], k_class_names[k], obj_finalizer, NULL);
    mjs_class_register(ctx, &g_ctx_class, "WebGLRenderingContext", ctx_finalizer, ctx_mark);
    mjs_class_register(ctx, &g_loc_class, "WebGLUniformLocation", plain_finalizer, NULL);
    mjs_class_register(ctx, &g_info_class, "WebGLActiveInfo", NULL, NULL);
    mjs_class_register(ctx, &g_prec_class, "WebGLShaderPrecisionFormat", NULL, NULL);

    g_cur = g_main = NULL;
    memset(&mvmz_webgl_stats, 0, sizeof mvmz_webgl_stats);
    g_has_packed_ds = mvmz_gl_has_extension("GL_OES_packed_depth_stencil");
    g_has_uint = mvmz_gl_has_extension("GL_OES_element_index_uint");
    g_has_deriv = mvmz_gl_has_extension("GL_OES_standard_derivatives");
    g_has_minmax = mvmz_gl_has_extension("GL_EXT_blend_minmax");
    g_bufsub_plain = getenv("MVMZ_BUFSUB") && !strcmp(getenv("MVMZ_BUFSUB"), "plain");
    g_gl_debug = getenv("MVMZ_GL_DEBUG") && atoi(getenv("MVMZ_GL_DEBUG")) > 0;
    g_canvas_buffers = getenv("MVMZ_CANVAS_BUFFERS") ? atoi(getenv("MVMZ_CANVAS_BUFFERS")) : MAX_CANVAS_BUFFERS;
    g_gl_trace_ms = getenv("MVMZ_GL_TRACE") ? atof(getenv("MVMZ_GL_TRACE")) : 0;
    if (getenv("MVMZ_UPLOAD_LOG"))
        g_upload_log_kb = atof(getenv("MVMZ_UPLOAD_LOG"));
    g_gl_time = g_gl_time_forced || (getenv("MVMZ_GL_TIME") && atoi(getenv("MVMZ_GL_TIME")) > 0);
    g_real_flush = getenv("MVMZ_GL_FLUSH") && atoi(getenv("MVMZ_GL_FLUSH")) > 0;
    // errors left by whatever used the GL before (a previous game in the same process): logged
    // here so they are not blamed on this game's first call
    for (int i = 0; i < 8; i++) {
        GLenum e = glGetError();
        if (e == GL_NO_ERROR)
            break;
        mvmz_log("webgl: GL error 0x%04x pending before init (left by earlier GL use)", e);
    }
    g_trace_slow_logged = g_trace_err_logged = 0;
    g_present_checks = 8;
    g_own_errors_logged = 0;
    if (g_canvas_buffers < 1 || g_canvas_buffers > MAX_CANVAS_BUFFERS)
        g_canvas_buffers = MAX_CANVAS_BUFFERS;
    g_gl_errors_logged = 0;
    g_has_vao = 0;
    if (mvmz_gl_has_extension("GL_OES_vertex_array_object") && !getenv("MVMZ_NO_VAO")) {
        p_glGenVertexArraysOES = (PFNGLGENVERTEXARRAYSOESPROC)mvmz_gl_proc("glGenVertexArraysOES");
        p_glDeleteVertexArraysOES = (PFNGLDELETEVERTEXARRAYSOESPROC)mvmz_gl_proc("glDeleteVertexArraysOES");
        p_glBindVertexArrayOES = (PFNGLBINDVERTEXARRAYOESPROC)mvmz_gl_proc("glBindVertexArrayOES");
        g_has_vao = p_glGenVertexArraysOES && p_glDeleteVertexArraysOES && p_glBindVertexArrayOES;
    }
    mvmz_log("webgl: extensions: vao %d, uint index %d, derivatives %d, blend minmax %d, packed depth/stencil %d",
             g_has_vao, g_has_uint, g_has_deriv, g_has_minmax, g_has_packed_ds);

    define_class(ctx, "WebGLRenderingContext", g_ctx_class, ctx_constructor, k_ctx_proto,
                 (int)(sizeof k_ctx_proto / sizeof k_ctx_proto[0]), k_ctx_getters,
                 (int)(sizeof k_ctx_getters / sizeof k_ctx_getters[0]));
    define_class(ctx, "WebGLUniformLocation", g_loc_class, illegal_constructor, NULL, 0, NULL, 0);
    define_class(ctx, "WebGLActiveInfo", g_info_class, illegal_constructor, NULL, 0, NULL, 0);
    define_class(ctx, "WebGLShaderPrecisionFormat", g_prec_class, illegal_constructor, NULL, 0, NULL, 0);
    for (int k = 0; k < K_COUNT; k++)
        define_class(ctx, k_class_names[k], k_class_id[k], illegal_constructor, NULL, 0, NULL, 0);
    return 0;
}

// ------------------------------------------------------------------ present, screenshots
static GLuint g_blit_prog, g_blit_vbo;
static GLint g_blit_rect;

static GLuint blit_compile(GLenum type, const char *src)
{
    GLuint s = glCreateShader(type);
    glShaderSource(s, 1, &src, NULL);
    glCompileShader(s);
    GLint ok = 0;
    glGetShaderiv(s, GL_COMPILE_STATUS, &ok);
    if (!ok) {
        char log[512] = "";
        glGetShaderInfoLog(s, sizeof log, NULL, log);
        mvmz_log("webgl: present shader failed: %s", log);
    }
    return s;
}

static int blit_init(void)
{
    if (g_blit_prog)
        return 1;
    static const char *vs = "attribute vec2 aPos; uniform vec4 uRect; varying vec2 vUv;\n"
                            "void main() { vUv = aPos; gl_Position = vec4(uRect.xy + aPos * uRect.zw, 0.0, 1.0); }\n";
    static const char *fs = "precision mediump float; varying vec2 vUv; uniform sampler2D uTex;\n"
                            "void main() { gl_FragColor = vec4(texture2D(uTex, vUv).rgb, 1.0); }\n";
    GLuint v = blit_compile(GL_VERTEX_SHADER, vs), f = blit_compile(GL_FRAGMENT_SHADER, fs);
    g_blit_prog = glCreateProgram();
    glAttachShader(g_blit_prog, v);
    glAttachShader(g_blit_prog, f);
    glBindAttribLocation(g_blit_prog, 0, "aPos");
    glLinkProgram(g_blit_prog);
    glDeleteShader(v);
    glDeleteShader(f);
    GLint ok = 0;
    glGetProgramiv(g_blit_prog, GL_LINK_STATUS, &ok);
    if (!ok) {
        mvmz_log("webgl: present program failed to link");
        glDeleteProgram(g_blit_prog);
        g_blit_prog = 0;
        return 0;
    }
    glUseProgram(g_blit_prog);
    glUniform1i(glGetUniformLocation(g_blit_prog, "uTex"), 0);
    g_blit_rect = glGetUniformLocation(g_blit_prog, "uRect");
    static const GLfloat quad[] = {0, 0, 1, 0, 0, 1, 1, 1};
    glGenBuffers(1, &g_blit_vbo);
    glBindBuffer(GL_ARRAY_BUFFER, g_blit_vbo);
    glBufferData(GL_ARRAY_BUFFER, sizeof quad, quad, GL_STATIC_DRAW);
    return 1;
}

void mvmz_webgl_present(int sw, int sh)
{
    mvmz_webgl_present_ex(sw, sh, 0, NULL, NULL);
}

unsigned mvmz_webgl_shown_frame(int *w, int *h)
{
    WglCtx *c = g_main;
    if (!c || !c->fbo) {
        *w = *h = 0;
        return 0;
    }
    *w = c->fb_w;
    *h = c->fb_h;
    return c->ring_tex[c->shown_i];
}

void mvmz_webgl_present_ex(int sw, int sh, int scaling, void (*overlay)(void *ud), void *ud)
{
    dead_flush();
    WglCtx *c = g_main;
    if (!c || !c->fbo || sw <= 0 || sh <= 0)
        return;
    int chk = g_present_checks > 0 || g_gl_debug;
    if (g_present_checks > 0)
        g_present_checks--;
#define PCHK(what) \
    do { \
        if (chk) \
            own_gl_check("present: " what, c->fb_w, c->fb_h); \
    } while (0)
    PCHK("the frame's calls before present");
    // save the state the blit touches (once per frame; WebGL state must look untouched)
    GLint fb = 0, prog = 0, active = GL_TEXTURE0, tex = 0, abuf = 0, vp[4] = {0, 0, 0, 0}, vao = 0;
    GLint a_en = 0, a_size = 4, a_type = GL_FLOAT, a_norm = 0, a_stride = 0, a_buf = 0;   // GL defaults
    GLboolean cmask[4];
    void *a_ptr = NULL;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fb);
    glGetIntegerv(GL_CURRENT_PROGRAM, &prog);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &abuf);
    glGetIntegerv(GL_VIEWPORT, vp);
    glGetBooleanv(GL_COLOR_WRITEMASK, cmask);
    GLboolean en_scissor = glIsEnabled(GL_SCISSOR_TEST), en_blend = glIsEnabled(GL_BLEND),
              en_depth = glIsEnabled(GL_DEPTH_TEST), en_stencil = glIsEnabled(GL_STENCIL_TEST),
              en_cull = glIsEnabled(GL_CULL_FACE);
    GLfloat clear[4];
    glGetFloatv(GL_COLOR_CLEAR_VALUE, clear);
    if (g_has_vao) {
        glGetIntegerv(GL_VERTEX_ARRAY_BINDING_OES, &vao);
        p_glBindVertexArrayOES(0);
    }
    glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_ENABLED, &a_en);
    glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_SIZE, &a_size);
    glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_TYPE, &a_type);
    glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_NORMALIZED, &a_norm);
    glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_STRIDE, &a_stride);
    glGetVertexAttribiv(0, GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING, &a_buf);
    glGetVertexAttribPointerv(0, GL_VERTEX_ATTRIB_ARRAY_POINTER, &a_ptr);
    glActiveTexture(GL_TEXTURE0);
    glGetIntegerv(GL_TEXTURE_BINDING_2D, &tex);
    PCHK("saving the state");

    // the frame that drew since the last present is the one to show; the next draws go to the
    // next buffer of the ring. A frame that drew nothing (MV skips rendering on slow frames)
    // shows the last one again.
    if (c->drawn) {
        c->shown_i = c->draw_i;
        c->drawn = 0;
        if (c->nring > 1) {
            c->draw_i = (c->draw_i + 1) % c->nring;
            c->fbo = c->ring_fbo[c->draw_i];
            c->color_tex = c->ring_tex[c->draw_i];
            if ((GLuint)fb == c->ring_fbo[c->shown_i])
                fb = (GLint)c->fbo;   // the script had the default framebuffer bound
        }
    }
    if (blit_init()) {
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
        glViewport(0, 0, sw, sh);
        glDisable(GL_SCISSOR_TEST);
        glDisable(GL_BLEND);
        glDisable(GL_DEPTH_TEST);
        glDisable(GL_STENCIL_TEST);
        glDisable(GL_CULL_FACE);
        glColorMask(1, 1, 1, 1);
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
        // fit the canvas into the screen, keeping its aspect ratio (or not: stretch); integer:
        // the largest whole factor that fits (fit when the canvas is bigger than the screen)
        double sx = (double)sw / c->fb_w, sy = (double)sh / c->fb_h, s = sx < sy ? sx : sy;
        if (scaling == 2 && s >= 1)
            s = (double)(int)s;
        double w = c->fb_w * s / sw * 2, h = c->fb_h * s / sh * 2;
        if (scaling == 3)
            w = h = 2;
        glUseProgram(g_blit_prog);
        glUniform4f(g_blit_rect, (GLfloat)(-w / 2), (GLfloat)(-h / 2), (GLfloat)w, (GLfloat)h);
        glBindTexture(GL_TEXTURE_2D, c->ring_tex[c->shown_i]);
        GLint filt = scaling == 1 || scaling == 2 ? GL_NEAREST : GL_LINEAR;
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, filt);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, filt);
        glBindBuffer(GL_ARRAY_BUFFER, g_blit_vbo);
        glEnableVertexAttribArray(0);
        glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, 0);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        PCHK("the blit");
        if (overlay) {
            // the overlay blends and uploads text: keep the script's blend and unpack state
            GLint bs_rgb, bd_rgb, bs_a, bd_a, be_rgb, be_a, unpack;
            glGetIntegerv(GL_BLEND_SRC_RGB, &bs_rgb);
            glGetIntegerv(GL_BLEND_DST_RGB, &bd_rgb);
            glGetIntegerv(GL_BLEND_SRC_ALPHA, &bs_a);
            glGetIntegerv(GL_BLEND_DST_ALPHA, &bd_a);
            glGetIntegerv(GL_BLEND_EQUATION_RGB, &be_rgb);
            glGetIntegerv(GL_BLEND_EQUATION_ALPHA, &be_a);
            glGetIntegerv(GL_UNPACK_ALIGNMENT, &unpack);
            overlay(ud);
            glBindFramebuffer(GL_FRAMEBUFFER, 0);
            glBlendFuncSeparate((GLenum)bs_rgb, (GLenum)bd_rgb, (GLenum)bs_a, (GLenum)bd_a);
            glBlendEquationSeparate((GLenum)be_rgb, (GLenum)be_a);
            glPixelStorei(GL_UNPACK_ALIGNMENT, unpack);
        }
    }

    PCHK("the overlay");
    glBindTexture(GL_TEXTURE_2D, (GLuint)tex);
    PCHK("restoring the texture binding");
    glActiveTexture((GLenum)active);
    glBindBuffer(GL_ARRAY_BUFFER, (GLuint)a_buf);
    PCHK("restoring the active texture unit and array buffer");
    {
        // The PS4 driver answers the attribute queries with values glVertexAttribPointer refuses
        // (run J: 0x0501 INVALID_ENUM here, when the script never set attribute 0): put back only
        // what is valid, the GL defaults otherwise.
        static int bad_logged;
        int ok_type = a_type == GL_BYTE || a_type == GL_UNSIGNED_BYTE || a_type == GL_SHORT ||
                      a_type == GL_UNSIGNED_SHORT || a_type == GL_FIXED || a_type == GL_FLOAT;
        int ok_size = a_size >= 1 && a_size <= 4;
        if ((!ok_type || !ok_size || a_stride < 0) && !bad_logged) {
            bad_logged = 1;
            mvmz_log("webgl: present: attribute 0 read back as size %d, type 0x%x, stride %d, buffer %d, "
                     "pointer %p, enabled %d: restored with the GL defaults for the invalid ones",
                     a_size, a_type, a_stride, a_buf, a_ptr, a_en);
        }
        glVertexAttribPointer(0, ok_size ? a_size : 4, ok_type ? (GLenum)a_type : GL_FLOAT,
                              (GLboolean)a_norm, a_stride >= 0 ? a_stride : 0, a_ptr);
    }
    PCHK("restoring attribute 0's pointer");
    if (a_en)
        glEnableVertexAttribArray(0);
    else
        glDisableVertexAttribArray(0);
    glBindBuffer(GL_ARRAY_BUFFER, (GLuint)abuf);
    if (g_has_vao)
        p_glBindVertexArrayOES((GLuint)vao);
    PCHK("restoring the vertex array");
    glUseProgram((GLuint)prog);
    PCHK("restoring the program");
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)fb);
    PCHK("restoring the framebuffer binding");
    glViewport(vp[0], vp[1], vp[2], vp[3]);
    glColorMask(cmask[0], cmask[1], cmask[2], cmask[3]);
    glClearColor(clear[0], clear[1], clear[2], clear[3]);
#define RESTORE(cap, on) (on ? glEnable(cap) : glDisable(cap))
    RESTORE(GL_SCISSOR_TEST, en_scissor);
    RESTORE(GL_BLEND, en_blend);
    RESTORE(GL_DEPTH_TEST, en_depth);
    RESTORE(GL_STENCIL_TEST, en_stencil);
    RESTORE(GL_CULL_FACE, en_cull);
#undef RESTORE
    PCHK("restoring viewport, masks and caps");
#undef PCHK
}

void mvmz_webgl_frame_size(int *w, int *h)
{
    *w = g_main && g_main->fbo ? g_main->fb_w : 0;
    *h = g_main && g_main->fbo ? g_main->fb_h : 0;
}

uint8_t *mvmz_webgl_read_frame(int *w, int *h)
{
    WglCtx *c = g_main;
    if (!c || !c->fbo)
        return NULL;
    size_t row = (size_t)c->fb_w * 4;
    uint8_t *px = malloc(row * (size_t)c->fb_h);
    uint8_t *tmp = malloc(row);
    if (!px || !tmp) {
        free(px);
        free(tmp);
        return NULL;
    }
    GLint fb, pack;
    glGetIntegerv(GL_FRAMEBUFFER_BINDING, &fb);
    glGetIntegerv(GL_PACK_ALIGNMENT, &pack);
    glBindFramebuffer(GL_FRAMEBUFFER, c->ring_fbo[c->drawn ? c->draw_i : c->shown_i]);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, c->fb_w, c->fb_h, GL_RGBA, GL_UNSIGNED_BYTE, px);
    glPixelStorei(GL_PACK_ALIGNMENT, pack);
    glBindFramebuffer(GL_FRAMEBUFFER, (GLuint)fb);
    for (int y = 0; y < c->fb_h / 2; y++) {
        uint8_t *a = px + (size_t)y * row, *b = px + (size_t)(c->fb_h - 1 - y) * row;
        memcpy(tmp, a, row);
        memcpy(a, b, row);
        memcpy(b, tmp, row);
    }
    free(tmp);
    *w = c->fb_w;
    *h = c->fb_h;
    return px;
}
