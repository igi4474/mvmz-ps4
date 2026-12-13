#pragma once
// Launcher UI: game picker (picker.c) and in-game menu (menu.c), drawn with ui_gl.h.
// The platform supplies input and presentation through UiIO, so the same code runs on the PS4
// (SDL controllers, swap) and in the PC test harness (scripted buttons, screenshots).
#include "ui/settings.h"
#include "ui/ui_gl.h"

enum {
    UI_B_UP = 1 << 0,
    UI_B_DOWN = 1 << 1,
    UI_B_LEFT = 1 << 2,
    UI_B_RIGHT = 1 << 3,
    UI_B_CROSS = 1 << 4,
    UI_B_CIRCLE = 1 << 5,
    UI_B_SQUARE = 1 << 6,
    UI_B_TRIANGLE = 1 << 7,
    UI_B_OPTIONS = 1 << 8,
    UI_B_TOUCHPAD = 1 << 9,
    UI_B_L1 = 1 << 10,
    UI_B_R1 = 1 << 11,
};

typedef struct {
    // Buttons held now (UI_B_*). Called once per UI frame.
    unsigned (*buttons)(void *ud);
    // Binds the framebuffer to draw into; returns its size.
    void (*begin)(void *ud, int *w, int *h);
    // Shows the frame (PS4: swap, paced by vsync). Returns 1 if the app must quit now.
    int (*present)(void *ud);
    // Seconds since some fixed point (real clock; the PC harness steps 1/60 s per frame).
    double (*now)(void *ud);
    void *ud;
} UiIO;

// ---- shared helpers (ui_common.c)
// Edge-triggered buttons with key repeat for the d-pad (first repeat 0.35 s, then every 0.09 s).
typedef struct {
    unsigned held, pressed;   // pressed: went down this frame, or repeated
    double down_at[16], next_rep[16];
    unsigned swallow;         // ignored until released (the button that opened a screen)
} UiInput;
void ui_input_update(UiInput *in, unsigned held, double now);

float ui_ease_out(float t);         // cubic, 0..1
float ui_ease_in_out(float t);
float ui_approach(float cur, float target, float rate, float dt);   // exponential smoothing

// The animated background: deep gradient with slowly drifting soft lights.
void ui_draw_background(double t, float alpha);
// A button hint: the PS button symbol in its colour disc, then the label. Returns the width.
float ui_hint(float x, float y, unsigned button, const char *label);
float ui_hint_width(unsigned button, const char *label);
// "3 minutes ago" etc. for a unix time (0: "Never played").
void ui_ago(long long t, char *out, int sz);

// ---- palette
#define UI_TEXT ui_rgba(244, 245, 252, 1)
#define UI_DIM ui_rgba(160, 166, 190, 1)
#define UI_FAINT ui_rgba(110, 116, 140, 1)
#define UI_ACCENT ui_rgba(122, 162, 255, 1)
#define UI_ACCENT2 ui_rgba(176, 120, 255, 1)
#define UI_WARN ui_rgba(255, 196, 92, 1)
#define UI_BAD ui_rgba(255, 112, 120, 1)
#define UI_MV ui_rgba(255, 158, 84, 1)
#define UI_MZ ui_rgba(84, 190, 255, 1)

// ---- picker (picker.c)
// Shows the game list of games_dir until a game is chosen (returns 0, folder name in out) or the
// user quits (returns 1). The GL context must be current; music plays through ui_music_render,
// which the platform's audio callback calls while the picker runs.
int ui_picker_run(const UiIO *io, const char *games_dir, char *out, int outsz);
// The next ui_picker_run starts with the boot splash: black, "made by igi4474" fades in and out
// (about 2 s), then the picker fades in; any button skips it. The games are scanned behind its
// first black part. The launcher asks for it on a cold start only.
void ui_picker_splash(int on);
// Optional logo PNG drawn above the splash text and next to the picker watermark; a missing or
// unreadable file means text only. NULL = none.
void ui_picker_logo(const char *png_path);
// Title (System.json, package.json, <title>, else the folder) and engine ('V', 'Z', 0) of a game.
int ui_game_info(const char *games_dir, const char *folder, char *title, int tsz, int *engine);

// ---- in-game menu (menu.c)
enum { UI_MENU_RESUME, UI_MENU_QUIT_TO_LIST, UI_MENU_QUIT_APP };
typedef struct {
    const char *title;     // the game's title
    int engine;            // 'V' MV, 'Z' MZ, 0 unknown
    unsigned frame_tex;    // the game's last frame (GL texture)
    int frame_w, frame_h;
    int frame_flip;        // 1: framebuffer orientation (rows bottom-up), as WebGL's frames are
    UiGlobal *global;      // edited live; saved when the menu closes
    UiGame *game;
    const char *game_folder;
    // called when a setting changes, to apply it at once (volume, scaling, FPS limit, ...)
    void (*apply)(void *ud);
    void *apply_ud;
    int engines;               // 1: the app has both JS engines (the "JS engine" row can change)
    const char *engine_now;    // the engine running this game ("QuickJS", "JavaScriptCore")
    // the start-up JIT check (host/jitprobe.c), for the "JIT check" row
    int jit_state;             // UI_JIT_*
    // "Retry JIT check": removes the probe's markers (the next start probes again); 0 when done
    int (*jit_retry)(void *ud);
} UiMenu;
enum { UI_JIT_NONE, UI_JIT_PASSED, UI_JIT_FAILED, UI_JIT_RETRY };   // NONE: one engine, no check
int ui_menu_run(const UiIO *io, UiMenu *m);

// FPS counter in a corner (UI_FPS_*), drawn over the game frame.
void ui_fps_counter(int corner, double fps, double frame_ms);

// Error screen after a game stopped with an error: message lines, Cross to go back. Returns when
// the user presses Cross (or the app must quit).
void ui_error_screen(const UiIO *io, const char *title, const char *message);
