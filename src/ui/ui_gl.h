#pragma once
// Native UI drawing (game picker, in-game menu, FPS counter) with GLES2: anti-aliased rounded
// rectangles from a signed distance field (fills, vertical gradients, borders, soft shadows),
// text from FreeType (src/canvas/font.c) cached as textures, images with rounded corners.
// Coordinates are in a 1920x1080 design space mapped onto the target framebuffer. A transform and
// opacity stack makes transitions cheap. Colours are straight alpha; blending is premultiplied.
#include <stdint.h>

typedef struct {
    float r, g, b, a;
} UiColor;

static inline UiColor ui_rgba(int r, int g, int b, float a)
{
    UiColor c = {r / 255.0f, g / 255.0f, b / 255.0f, a};
    return c;
}

typedef struct {
    unsigned tex;
    int w, h;
} UiImage;

enum { UI_LEFT, UI_CENTER, UI_RIGHT };

// Loads the UI fonts (Inter, and a CJK fallback if present) from dir; 0 = ok.
int ui_fonts_load(const char *dir);
int ui_init(void);   // GL programs; 0 = ok. Needs the GL context current.
// Draws into the currently bound framebuffer of size fbw x fbh. Sets the GL state it needs
// (blend, viewport, program); the caller restores what it cares about.
void ui_begin(int fbw, int fbh);
void ui_end(void);
void ui_clear(UiColor c);

// Transform stack: translate by (dx, dy), then scale by s around (cx, cy); alpha multiplies.
void ui_push(float dx, float dy, float s, float cx, float cy, float alpha);
void ui_pop(void);

void ui_rect(float x, float y, float w, float h, float radius, UiColor top, UiColor bottom);
void ui_border(float x, float y, float w, float h, float radius, float width, UiColor c);
void ui_shadow(float x, float y, float w, float h, float radius, float blur, UiColor c);
void ui_circle(float cx, float cy, float r, float soft, UiColor c);

UiImage ui_image_rgba(const uint8_t *rgba, int w, int h);   // straight alpha
UiImage ui_image_file(const char *path);                      // PNG/JPEG; tex 0 if unreadable
void ui_image_free(UiImage *im);
void ui_image(const UiImage *im, float x, float y, float w, float h, float radius, float alpha);
// A GL texture (e.g. the game's last frame); flip_y for framebuffer textures; smooth filtering.
void ui_texture(unsigned tex, float x, float y, float w, float h, int flip_y, int smooth, float alpha);

// Text: y is the baseline. weight 400/600/700. max_w > 0 shortens with an ellipsis. Returns width.
float ui_text(const char *utf8, float x, float y, float px, int weight, UiColor c, int align, float max_w);
float ui_text_width(const char *utf8, float px, int weight);
void ui_text_cache_trim(void);   // drops text textures not drawn for a while (once per frame)
