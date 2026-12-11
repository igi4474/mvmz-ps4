// PS4 GL context: SDL2 (PacBrew port) + Piglet. Setup follows mkxp-z-ps4: one 1920x1080 window
// that is never resized (resizing loses the GL context), OpenGL ES 2 profile, and the runtime
// shader compiler: Piglet + Shacc modules loaded from a folder the user fills (they are Sony
// files and never ship with this project). We look in our own folder first, then reuse
// mkxp-z's, so users don't copy them twice.
#include "gl/glctx.h"

#include <string.h>
#include <sys/stat.h>

#include <SDL.h>

#include "gl/gl.h"
#include "host/log.h"
#include "platform/ps4/ps4.h"

static SDL_Window *g_win;
static SDL_GLContext g_ctx;

static int has_modules(const char *dir)
{
    char p[256];
    struct stat st;
    snprintf(p, sizeof p, "%s/libScePigletv2VSH.sprx", dir);
    if (stat(p, &st) != 0)
        return 0;
    snprintf(p, sizeof p, "%s/libSceShaccVSH.sprx", dir);
    return stat(p, &st) == 0;
}

const char *mvmz_ps4_modules_dir(void)
{
    static const char *const dirs[] = {MVMZ_PS4_DATA "/modules", "/data/mkxp-z/modules", NULL};
    for (int i = 0; dirs[i]; i++)
        if (has_modules(dirs[i]))
            return dirs[i];
    return NULL;
}

int mvmz_gl_create(const MvmzGlConfig *cfg)
{
    const char *mods = mvmz_ps4_modules_dir();
    if (!mods) {
        mvmz_log("gl: shader compiler modules not found in " MVMZ_PS4_DATA "/modules or /data/mkxp-z/modules");
        return -1;
    }
    mvmz_log("gl: shader compiler modules from %s", mods);
    SDL_SetHint(SDL_HINT_PS4_PIGLET_MODULES_PATH, mods);
    if (SDL_InitSubSystem(SDL_INIT_VIDEO) < 0) {
        mvmz_log("gl: SDL video init failed: %s", SDL_GetError());
        return -1;
    }
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 2);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
    g_win = SDL_CreateWindow("mvmz-ps4", 0, 0, 1920, 1080, SDL_WINDOW_OPENGL);
    if (!g_win) {
        mvmz_log("gl: SDL_CreateWindow failed: %s", SDL_GetError());
        return -1;
    }
    g_ctx = SDL_GL_CreateContext(g_win);
    if (!g_ctx) {
        mvmz_log("gl: SDL_GL_CreateContext failed: %s", SDL_GetError());
        return -1;
    }
    SDL_GL_SetSwapInterval(cfg->vsync ? 1 : 0);
    mvmz_log("gl: SDL %s + Piglet | %s | %s | %s", SDL_GetCurrentVideoDriver(), (const char *)glGetString(GL_VENDOR),
             (const char *)glGetString(GL_RENDERER), (const char *)glGetString(GL_VERSION));
    return 0;
}

void mvmz_gl_present(void)
{
    SDL_GL_SwapWindow(g_win);
}

int mvmz_gl_set_swap_interval(int n)
{
    int rc = SDL_GL_SetSwapInterval(n);
    mvmz_log("gl: swap interval %d%s", n, rc ? " refused" : "");
    return rc ? -1 : 0;
}

void mvmz_gl_destroy(void)
{
    // Release the context before the process ends (mkxp-z-ps4 patch 0004: Piglet keeps it otherwise).
    if (g_ctx) {
        SDL_GL_MakeCurrent(g_win, NULL);
        SDL_GL_DeleteContext(g_ctx);
        g_ctx = NULL;
    }
    if (g_win) {
        SDL_DestroyWindow(g_win);
        g_win = NULL;
    }
}

void mvmz_gl_release_current(void)
{
    SDL_GL_MakeCurrent(g_win, NULL);
}

int mvmz_gl_make_current(void)
{
    if (SDL_GL_MakeCurrent(g_win, g_ctx) != 0) {
        mvmz_log("gl: SDL_GL_MakeCurrent failed: %s", SDL_GetError());
        return -1;
    }
    return 0;
}

const char *mvmz_gl_backend(void)
{
    return "SDL2 + Piglet";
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
    return SDL_GL_GetProcAddress(name);
}

void mvmz_gl_screen_size(int *w, int *h)
{
    *w = 1920;
    *h = 1080;
}
