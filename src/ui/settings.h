#pragma once
// Launcher settings, all inside the data folder (PS4: /data/mvmz-ps4), never in game folders:
//   settings.ini            volume, screen scaling, FPS counter, JS engine (all games)
//   settings/<game>.ini     FPS limit, confirm button, when behind, JS engine, string resolver (per game)
//   history.txt             when each game was last started (the picker sorts by it)

enum { UI_SCREEN_FIT_SMOOTH, UI_SCREEN_FIT_SHARP, UI_SCREEN_INTEGER, UI_SCREEN_STRETCH, UI_SCREEN_N };
enum { UI_FPS_OFF, UI_FPS_TL, UI_FPS_TR, UI_FPS_BL, UI_FPS_BR, UI_FPS_N };
// The JS engine (src/js/engine.h): auto = JavaScriptCore when its JIT works, else QuickJS. A game's
// "auto" follows the global setting (settings.ini "engine=", no menu row). Never JSC without its JIT.
enum { UI_ENGINE_AUTO, UI_ENGINE_QUICKJS, UI_ENGINE_JSC, UI_ENGINE_N };
extern const char *const ui_engine_keys[UI_ENGINE_N];   // "auto", "quickjs", "jsc" (ini values)
int ui_engine_from_key(const char *v);                   // -1 for anything else (a typo is not "auto")

typedef struct {
    int volume;       // 0-100 (steps of 10)
    int screen;       // UI_SCREEN_*
    int fps_corner;   // UI_FPS_*
    int music;        // picker music on/off
    int engine;       // UI_ENGINE_*
} UiGlobal;

typedef struct {
    int fps_limit;        // 60, 30, 20, 15
    int confirm_circle;   // 1: Circle confirms, Cross cancels (Japanese layout)
    int slow_down;        // "When behind": 1 = one game update per frame (slow motion), 0 = catch up
    int engine;           // UI_ENGINE_*: auto follows UiGlobal.engine
    int strres;           // the string resolver for obfuscated plugins (src/js/strres.c): 1 on (default);
                          // "string_resolver=off" in the game's ini, no menu row
} UiGame;

void ui_settings_root(const char *dir);   // default /data/mvmz-ps4 (PC tests: a temp folder)
void ui_global_load(UiGlobal *g);
void ui_global_save(const UiGlobal *g);
void ui_game_load(const char *folder, UiGame *s);
void ui_game_save(const char *folder, const UiGame *s);
long long ui_history_get(const char *folder);   // unix time, 0 = never
void ui_history_touch(const char *folder);

// The FPS limit steps (divisors of 60 Hz) and helpers for sliders.
extern const int ui_fps_steps[4];
int ui_fps_step_index(int fps);
