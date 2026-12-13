#pragma once
// The MV/MZ runtime: one game, from index.html to quit. Shared by PC and PS4; the platform
// passes its GL presentation and pacing in MvmzPlatform.
#include <stdint.h>

// The app with both engines (src/js/engine.h) links runtime.c twice: the JSC copy is renamed.
// mvmz_runtime_find_index is the same in both; callers outside the engines use the QuickJS one.
#ifdef MVMZ_JS_JSC
#define mvmz_runtime_run mvmz_jsc_runtime_run
#define mvmz_runtime_find_index mvmz_jsc_runtime_find_index
#define mvmz_runtime_pause_clock mvmz_jsc_runtime_pause_clock
#define mvmz_runtime_set_max_updates mvmz_jsc_runtime_set_max_updates
#define mvmz_runtime_set_gc_policy mvmz_jsc_runtime_set_gc_policy
#endif

// A gamepad as the platform reads it, in the standard Gamepad mapping (DESIGN 5.6).
typedef struct {
    int connected;
    char id[64];
    float buttons[17];   // 0..1
    float axes[4];       // -1..1: left x, left y, right x, right y
} MvmzPad;

typedef struct {
    // Draws the frame to the screen and swaps (PS4: waits for vsync). Returns ms spent.
    double (*present)(void);
    // Called once per frame before the tasks; returns 1 to quit (PS4: menu, system quit).
    int (*poll)(void);
    // 1 if present() already paces at the display rate (vsync); 0: the runtime sleeps to 60 Hz.
    int paced_by_present;
    // Optional: fills the four pads once per frame, before the tasks (PS4: DS4 through SDL).
    void (*pads)(MvmzPad pads[4]);
} MvmzPlatform;

typedef struct {
    const char *game_dir;       // folder holding index.html (the www/ folder for MV deployments)
    const char *storage_file;   // localStorage persisted here (NULL = not kept between runs)
    // The game's drive C: for Windows paths: process.env.USERPROFILE is C:\Users\player, APPDATA
    // C:\Users\player\AppData\Roaming, TEMP ...\AppData\Local\Temp, and so on (src/nwjs/nwjs.js);
    // the fs module maps them into this folder, which it may write. Created with that layout.
    // NULL: <game folder>/mvmz-user.
    const char *user_dir;
    const char *shot_dir;       // screenshots from the test API (NULL = refused)
    const char *test_scripts[8];   // PC tests: scripts run after the prelude, in order (__mvmzTest API)
    int virtual_clock;          // 1: the clock advances exactly 1/60 s per frame (tests)
    int max_frames;             // 0 = no limit
    int strres;                 // obfuscator.io string resolver (default on)
    int log_scripts;            // log each game script's compile and run time
    double stats_interval;      // seconds between STATS lines (js/stats.h); 0 = none
} MvmzRuntimeConfig;

// Returns the exit code: the game's nw.App.quit()/window.close() -> 0, the test API's exit(n) -> n,
// boot failure (no index.html, prelude error) -> 1, frame limit reached -> 2.
int mvmz_runtime_run(const MvmzRuntimeConfig *cfg, const MvmzPlatform *pf);

// For tools: the folder MV/MZ code runs from (game_dir, or game_dir/www if index.html is there).
// Returns 0, or -1 if neither holds index.html.
int mvmz_runtime_find_index(const char *game_dir, char *out, unsigned outsz);
// Takes ms out of performance.now() and the frame clock (call from the runtime thread, e.g. in
// present, after a pause such as the in-game menu): games then do not try to catch up.
void mvmz_runtime_pause_clock(double ms);
// At most n MV/MZ game updates per rendered frame (menu "When behind": 1 = slow down instead of
// catching up); 0 = the engine's own rule. Any thread; read every frame.
void mvmz_runtime_set_max_updates(int n);
// JS collections: MVMZ_GC_AUTO = QuickJS's rule (collect when the heap grew by half);
// MVMZ_GC_SCENE = collect at a scene change after a fade-out (black screen), and let the heap at
// least double (or grow 64 MB)
// before an automatic collection. Before mvmz_runtime_run (PC: MVMZ_GC=scene).
enum { MVMZ_GC_AUTO, MVMZ_GC_SCENE };
void mvmz_runtime_set_gc_policy(int policy);
