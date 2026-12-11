// PC GL context: EGL + OpenGL ES 2.0, offscreen, through the system's libEGL (Mesa). libEGL is
// opened at run time so no EGL/GLES development package is needed. Prefers Mesa's surfaceless
// platform (no window system), falls back to a pbuffer on the default display.
#include "gl/glctx.h"

#include <dlfcn.h>
#include <string.h>

#include <EGL/egl.h>
#include <EGL/eglext.h>

#include "gl/gl.h"
#include "host/log.h"

#define MVMZ_GL_DEFINE(name, type) type mvmz_##name;
MVMZ_GL_FUNCS(MVMZ_GL_DEFINE)
#undef MVMZ_GL_DEFINE

static void *g_lib;
static EGLDisplay g_dpy = EGL_NO_DISPLAY;
static EGLContext g_ctx = EGL_NO_CONTEXT;
static EGLSurface g_surf = EGL_NO_SURFACE;
static int g_pb_w, g_pb_h;
static const char *g_backend = "none";

#define EGLFN(name) static __typeof__(&name) p_##name
EGLFN(eglGetProcAddress);
EGLFN(eglGetDisplay);
EGLFN(eglInitialize);
EGLFN(eglBindAPI);
EGLFN(eglChooseConfig);
EGLFN(eglCreateContext);
EGLFN(eglCreatePbufferSurface);
EGLFN(eglMakeCurrent);
EGLFN(eglQueryString);
EGLFN(eglGetError);
EGLFN(eglTerminate);
EGLFN(eglDestroyContext);
EGLFN(eglDestroySurface);

int mvmz_gl_create(const MvmzGlConfig *cfg)
{
    g_lib = dlopen("libEGL.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!g_lib) {
        mvmz_log("gl: cannot open libEGL.so.1: %s", dlerror());
        return -1;
    }
#define LOAD(name)                                                       \
    if (!(p_##name = (__typeof__(p_##name))dlsym(g_lib, #name))) {      \
        mvmz_log("gl: libEGL lacks %s", #name);                          \
        return -1;                                                       \
    }
    LOAD(eglGetProcAddress) LOAD(eglGetDisplay) LOAD(eglInitialize) LOAD(eglBindAPI) LOAD(eglChooseConfig)
    LOAD(eglCreateContext) LOAD(eglCreatePbufferSurface) LOAD(eglMakeCurrent) LOAD(eglQueryString)
    LOAD(eglGetError) LOAD(eglTerminate) LOAD(eglDestroyContext) LOAD(eglDestroySurface)
#undef LOAD

    const char *client_ext = p_eglQueryString(EGL_NO_DISPLAY, EGL_EXTENSIONS);
    PFNEGLGETPLATFORMDISPLAYEXTPROC getPlatformDisplay =
        (PFNEGLGETPLATFORMDISPLAYEXTPROC)p_eglGetProcAddress("eglGetPlatformDisplayEXT");
    int surfaceless = 0;
    if (client_ext && strstr(client_ext, "EGL_MESA_platform_surfaceless") && getPlatformDisplay) {
        g_dpy = getPlatformDisplay(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
        surfaceless = g_dpy != EGL_NO_DISPLAY;
    }
    if (g_dpy == EGL_NO_DISPLAY)
        g_dpy = p_eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGLint major = 0, minor = 0;
    if (g_dpy == EGL_NO_DISPLAY || !p_eglInitialize(g_dpy, &major, &minor)) {
        mvmz_log("gl: eglInitialize failed (0x%x)", p_eglGetError());
        return -1;
    }
    p_eglBindAPI(EGL_OPENGL_ES_API);
    const EGLint cfg_attr[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_SURFACE_TYPE,
                               surfaceless ? 0 : EGL_PBUFFER_BIT, EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8,
                               EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8, EGL_DEPTH_SIZE, 24, EGL_STENCIL_SIZE, 8,
                               EGL_NONE};
    EGLConfig conf;
    EGLint n = 0;
    if (!p_eglChooseConfig(g_dpy, cfg_attr, &conf, 1, &n) || n < 1) {
        mvmz_log("gl: no suitable EGL config (0x%x)", p_eglGetError());
        return -1;
    }
    const EGLint ctx_attr[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
    g_ctx = p_eglCreateContext(g_dpy, conf, EGL_NO_CONTEXT, ctx_attr);
    if (g_ctx == EGL_NO_CONTEXT) {
        mvmz_log("gl: eglCreateContext failed (0x%x)", p_eglGetError());
        return -1;
    }
    if (!surfaceless) {
        const EGLint pb_attr[] = {EGL_WIDTH, cfg->width, EGL_HEIGHT, cfg->height, EGL_NONE};
        g_surf = p_eglCreatePbufferSurface(g_dpy, conf, pb_attr);
        g_pb_w = cfg->width;
        g_pb_h = cfg->height;
        if (g_surf == EGL_NO_SURFACE) {
            mvmz_log("gl: eglCreatePbufferSurface failed (0x%x)", p_eglGetError());
            return -1;
        }
    }
    if (!p_eglMakeCurrent(g_dpy, g_surf, g_surf, g_ctx)) {
        mvmz_log("gl: eglMakeCurrent failed (0x%x)", p_eglGetError());
        return -1;
    }
    int missing = 0;
#define LOADGL(name, type)                                               \
    if (!(mvmz_##name = (type)p_eglGetProcAddress(#name))) {            \
        mvmz_log("gl: missing %s", #name);                               \
        missing++;                                                       \
    }
    MVMZ_GL_FUNCS(LOADGL)
#undef LOADGL
    if (missing)
        return -1;
    g_backend = surfaceless ? "EGL surfaceless (Mesa)" : "EGL pbuffer";
    mvmz_log("gl: %s, EGL %d.%d, %s | %s | %s", g_backend, major, minor, (const char *)glGetString(GL_VENDOR),
             (const char *)glGetString(GL_RENDERER), (const char *)glGetString(GL_VERSION));
    return 0;
}

void mvmz_gl_present(void)
{
    glFlush();
}

int mvmz_gl_set_swap_interval(int n)
{
    (void)n;   // offscreen: nothing to wait for
    return -1;
}

void mvmz_gl_destroy(void)
{
    if (g_dpy == EGL_NO_DISPLAY)
        return;
    p_eglMakeCurrent(g_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    if (g_surf != EGL_NO_SURFACE)
        p_eglDestroySurface(g_dpy, g_surf);
    if (g_ctx != EGL_NO_CONTEXT)
        p_eglDestroyContext(g_dpy, g_ctx);
    p_eglTerminate(g_dpy);
    g_dpy = EGL_NO_DISPLAY;
}

void mvmz_gl_release_current(void)
{
    p_eglMakeCurrent(g_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
}

int mvmz_gl_make_current(void)
{
    if (!p_eglMakeCurrent(g_dpy, g_surf, g_surf, g_ctx)) {
        mvmz_log("gl: eglMakeCurrent failed (0x%x)", p_eglGetError());
        return -1;
    }
    return 0;
}

const char *mvmz_gl_backend(void)
{
    return g_backend;
}

int mvmz_gl_has_extension(const char *name)
{
    const char *ext = (const char *)glGetString(GL_EXTENSIONS);
    size_t n = strlen(name);
    for (const char *p = ext; p && (p = strstr(p, name)); p += n)
        if ((p == ext || p[-1] == ' ') && (p[n] == ' ' || p[n] == 0))
            return 1;
    return 0;
}

void *mvmz_gl_proc(const char *name)
{
    return p_eglGetProcAddress ? (void *)p_eglGetProcAddress(name) : NULL;
}

void mvmz_gl_screen_size(int *w, int *h)
{
    // surfaceless: no default framebuffer; pbuffer: the size it was created with
    *w = g_surf == EGL_NO_SURFACE ? 0 : g_pb_w;
    *h = g_surf == EGL_NO_SURFACE ? 0 : g_pb_h;
}
