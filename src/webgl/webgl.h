#pragma once
// WebGL 1 for the JS engine layer (src/js/mvmz_js.h: QuickJS, or JSC with MVMZ_JS_JSC) on top of OpenGL ES 2.0 (Piglet on PS4, Mesa through EGL on PC).
// Installs WebGLRenderingContext and the WebGL object classes on the global object. Every
// context draws its default framebuffer into an FBO of the canvas size; mvmz_webgl_present()
// scales the main one (the last context that drew into its default framebuffer) to the screen.
#include <stdint.h>

#include "js/mvmz_js.h"

#ifdef MVMZ_JS_JSC   // the binding compiled for JSC links next to the QuickJS one: its own names
#define mvmz_webgl_stats mvmz_webgl_jsc_stats
#define mvmz_webgl_init mvmz_webgl_jsc_init
#define mvmz_webgl_present mvmz_webgl_jsc_present
#define mvmz_webgl_present_ex mvmz_webgl_jsc_present_ex
#define mvmz_webgl_shown_frame mvmz_webgl_jsc_shown_frame
#define mvmz_webgl_read_frame mvmz_webgl_jsc_read_frame
#define mvmz_webgl_frame_size mvmz_webgl_jsc_frame_size
#define mvmz_webgl_check_errors mvmz_webgl_jsc_check_errors
#define mvmz_webgl_fix_glsl mvmz_webgl_jsc_fix_glsl
#define mvmz_webgl_time mvmz_webgl_jsc_time
#define mvmz_webgl_set_time mvmz_webgl_jsc_set_time
#define mvmz_webgl_set_upload_log mvmz_webgl_jsc_set_upload_log
#define mvmz_webgl_set_oom_handler mvmz_webgl_jsc_set_oom_handler
#define mvmz_webgl_release_dead mvmz_webgl_jsc_release_dead
#endif

typedef struct {
    uint64_t calls;       // WebGL method calls
    uint64_t draws;       // drawArrays/drawElements
    uint64_t upload_px;   // texImage2D/texSubImage2D pixels
    uint64_t heavy_ns;    // time inside the heavy GL calls (draws, uploads, clears, compiles)
    uint64_t realloc_n;   // bufferSubData calls turned into a whole-buffer bufferData (see webgl.c)
    uint64_t realloc_bytes;
    uint64_t tex_bytes;   // bytes sent by texImage2D/texSubImage2D
    uint64_t buf_bytes;   // bytes sent by bufferData/bufferSubData (whole-buffer re-uploads included)
    // Texture storage alive now (level 0 of 2D textures, as allocated by texImage2D): textures go
    // away with deleteTexture or when their JS object is collected
    uint64_t tex_live;
    uint32_t tex_live_n;
    uint32_t tex_oom;     // texImage2D calls that ran out of GL memory (before the retry)
} MvmzWebglStats;

extern MvmzWebglStats mvmz_webgl_stats;

// Call once per JS context, with the GL context current. Returns 0 on success.
int mvmz_webgl_init(mjs_ctx *ctx);
// Draws the main context's frame to the window-system framebuffer (screen_w x screen_h), keeping
// the WebGL state as it was. Does not swap (mvmz_gl_present does). No-op without a main context.
void mvmz_webgl_present(int screen_w, int screen_h);
// The same with a scaling mode (0 fit smooth, 1 fit sharp, 2 integer scale, 3 stretch; as
// UI_SCREEN_* in src/ui/settings.h) and an overlay hook called after the blit with the window
// framebuffer bound, before the WebGL state is restored (FPS counter, in-game menu).
void mvmz_webgl_present_ex(int screen_w, int screen_h, int scaling, void (*overlay)(void *ud), void *ud);
// The texture holding the frame shown last (framebuffer orientation) and its size; 0 if none.
unsigned mvmz_webgl_shown_frame(int *w, int *h);
// Reads the main context's frame as top-down RGBA (malloc'd, caller frees). NULL if none.
uint8_t *mvmz_webgl_read_frame(int *w, int *h);
// Size of the main context's drawing buffer, 0x0 if none.
void mvmz_webgl_frame_size(int *w, int *h);
// Logs GL errors raised since the last call (at most 20 lines per process). Call once per frame.
void mvmz_webgl_check_errors(const char *where);
// GLSL source as the binding hands it to the GL (reserved words of later GLSL versions renamed).
// malloc'd, caller frees; NULL if unchanged.
char *mvmz_webgl_fix_glsl(const char *src, size_t len);

// MVMZ_GL_TIME=1: total ms spent inside WebGL methods and their count (0 when off).
double mvmz_webgl_time(unsigned long *calls);
// The same as MVMZ_GL_TIME=1, for platforms without an environment (PS4 launch.txt); before init.
void mvmz_webgl_set_time(int on);
// Log texture uploads from elements of at least kb (0 = off; PC: MVMZ_UPLOAD_LOG=KB).
void mvmz_webgl_set_upload_log(double kb);
// Called when a texture upload runs out of GL memory, before one retry: the runtime collects JS
// garbage there, which deletes the textures of dead objects.
void mvmz_webgl_set_oom_handler(void (*fn)(void));
// Deletes now the GL objects of WebGL objects finalized outside a WebGL call (JSC: at the end of a
// runtime, its finalizers run when the context is released). No-op on QuickJS.
void mvmz_webgl_release_dead(void);
