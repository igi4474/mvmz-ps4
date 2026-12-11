#pragma once
// GL context for the platform. PS4: SDL2 window + Piglet (fixed 1920x1080 window, never resized).
// PC: offscreen EGL context (Mesa; used for tests and screenshot comparison).
// Everything renders into FBOs; mvmz_gl_present() shows the frame (PS4) or just flushes (PC).
#include <stdint.h>

typedef struct {
    int width, height;      // window / surface size
    int vsync;
} MvmzGlConfig;

int mvmz_gl_create(const MvmzGlConfig *cfg);   // 0 = ok (errors are logged)
void mvmz_gl_present(void);
int mvmz_gl_set_swap_interval(int n);      // 1 = wait for vsync, 0 = don't; 0 = accepted (PC offscreen: -1)
void mvmz_gl_destroy(void);
const char *mvmz_gl_backend(void);
// Hand the context to another thread: release on the creating thread, acquire on the other.
void mvmz_gl_release_current(void);
int mvmz_gl_make_current(void);
int mvmz_gl_has_extension(const char *name);  // from GL_EXTENSIONS
void *mvmz_gl_proc(const char *name);          // extension entry point, NULL if missing
// Size of the window-system framebuffer (0x0 when there is none: PC surfaceless).
void mvmz_gl_screen_size(int *w, int *h);
