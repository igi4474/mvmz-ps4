// PS4 app: the game picker (src/ui/picker.c), then the chosen game on the runtime
// (src/js/runtime.c) with the in-game menu on the touchpad (src/ui/menu.c).
//
// Start-up: if /data/mvmz-ps4/show-picker exists (written by "Quit to game list" before the app
// restarts itself) it is removed and the picker shows. Else /data/mvmz-ps4/launch.txt, if it
// names a game folder, starts that game directly (test runs). Else the picker.
//
// Everything written stays inside /data/mvmz-ps4: the game's own folder (MV/MZ saves go to save/
// next to index.html, as in the Windows build), the game's user folder /data/mvmz-ps4/user/<game>
// (drive C: of its Windows paths, localStorage.json), settings (src/ui/settings.h) and the log
// (/data/mvmz-ps4/log.txt, appended to, and klog).
//
// Threads, as in mkxp-z: the main thread owns SDL (events, controllers) and samples the pads;
// the runtime runs on a thread with a 16 MB stack that takes the GL context over (QuickJS may use
// 4 MB of stack; the main thread has 2 MB). The in-game menu runs inside present, on the runtime
// thread, so the game is paused while it is open. Audio: an SDL device at 48 kHz pulls the picker
// music or the mixer.
#include <pthread.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <SDL.h>

#include "audio/audio_js.h"
#include "audio/mixer.h"
#include "gl/gl.h"
#include "gl/glctx.h"
#include "host/clock.h"
#include "host/fileio.h"
#include "host/log.h"
#include "js/runtime.h"
#include "js/stats.h"
#include "platform/ps4/ps4.h"
#include "ui/music.h"
#include "ui/ui.h"
#include "spike/jitbench.h"
#include "webgl/webgl.h"

#include "js/engine.h"
#include "version.h"
#include "host/jitprobe.h"

// The JS engines of this build (src/js/engine.h): QuickJS alone, or QuickJS and JavaScriptCore
// (MVMZ_DUAL_ENGINE: scripts/build-ps4.sh --jsc). g_js is the one that runs the game, chosen at
// game start (choose_engine).
#ifdef MVMZ_DUAL_ENGINE
// spike/jsc/jsc_cpus.c: with MVMZ_TRIAL_SPREAD=1 the calling (game) thread keeps its core to
// itself and every thread started later (JSC's compilers and GC markers) goes to the other cores
void jsc_cpus_setup(void);
static const MvmzEngine *const k_engines[] = {&mvmz_engine_quickjs, &mvmz_engine_jsc};
#else
static const MvmzEngine *const k_engines[] = {&mvmz_engine_quickjs};
#endif
#define N_ENGINES ((int)(sizeof k_engines / sizeof k_engines[0]))
static const MvmzEngine *g_js = &mvmz_engine_quickjs;
static int g_jit_ok = -1;           // the JIT probe (host/jitprobe.c): 1 passed; -1 not run
#ifdef MVMZ_DUAL_ENGINE
static int g_jit_retry_asked;       // "Retry JIT check" chosen: the next start probes again
static int retry_jit_check(void *ud)
{
    (void)ud;
    if (mvmz_jit_probe_reset(MVMZ_PS4_DATA) != 0)
        return -1;
    g_jit_retry_asked = 1;
    return 0;
}
#endif
static int g_launch_engine = -1;    // launch.txt "engine auto|quickjs|jsc": UI_ENGINE_*, -1 none

#define GAMES MVMZ_PS4_DATA "/games"
#define MARKER MVMZ_PS4_DATA "/show-picker"
#define PS4_RAW_OPTIONS 4    // raw joystick buttons of the SDL2 PS4 driver (see read_pad)
#define PS4_RAW_TOUCHPAD 6

enum { AUDIO_SILENT, AUDIO_MUSIC, AUDIO_GAME };

static pthread_mutex_t g_pad_lock = PTHREAD_MUTEX_INITIALIZER;
static MvmzPad g_pads[4];
static unsigned g_ui_buttons;         // UI_B_* of all pads (for the UI screens)
static volatile int g_menu_req;       // touchpad (or L3+R3) pressed in game
static volatile int g_quit, g_done, g_audio_mode, g_audio_paused;
static int g_have_gl;
static MvmzRuntimeConfig g_cfg;
static int g_rc = 1;
static int g_after = UI_MENU_RESUME;  // what the menu asked for when the game ended
static UiGlobal g_global;
static UiGame g_game;
static char g_folder[256], g_title[256];
static int g_engine;
static int g_pad_log;                // launch.txt pad-log: log every raw button change and its mapping
// At 60 fps a frame that missed its vblank swaps at once (swap interval 0) instead of waiting for
// the next one, so a 17 ms frame costs 17 ms, not 33 (Piglet refuses interval -1). Runs 11-12: map
// stretches at 30-45 fps went to 55-60, no tearing seen. launch.txt "vsync-strict" turns it off.
static int g_late_swap = 1;
static int g_swap_now = 1;            // the swap interval set now (late-swap switches between 1 and 0)
static double g_last_swap, g_fps, g_frame_ms, g_fps_t0;
static int g_fps_frames;
static SDL_GameController *g_ctl[4];
static int g_pad_block;   // after the menu: the game sees no buttons until all are released

// ------------------------------------------------------------------ pads (main thread)
static float axis(SDL_GameController *c, SDL_GameControllerAxis a)
{
    float v = SDL_GameControllerGetAxis(c, a) / 32767.0f;
    return v < -1 ? -1 : v > 1 ? 1 : v;
}

// SDL game controller -> W3C standard mapping (buttons 0-16, axes 0-3). Cross is button 0 (MV/MZ:
// OK), circle 1 (cancel), square 2 (shift), triangle 3 (menu), L1/R1 4/5 (page up/down); the
// per-game "Confirm: Circle" setting swaps 0 and 1. Share (8) belongs to the system.
//
// Options and the touchpad are read as raw joystick buttons: the PacBrew SDL2 PS4 driver
// (src/joystick/ps4/SDL_sysjoystick.c) puts Options at b4 and the touchpad click at b6, and its
// default controller mapping calls those "back" and "start" (SDL_CONTROLLER_BUTTON_TOUCHPAD never
// fires). Found on run 8: the touchpad opened nothing.
static void read_pad(SDL_GameController *c, MvmzPad *p, unsigned *ui, int *menu)
{
    static const struct {
        int std;
        SDL_GameControllerButton b;
        unsigned ui;
    } map[] = {
        {0, SDL_CONTROLLER_BUTTON_A, UI_B_CROSS},
        {1, SDL_CONTROLLER_BUTTON_B, UI_B_CIRCLE},
        {2, SDL_CONTROLLER_BUTTON_X, UI_B_SQUARE},
        {3, SDL_CONTROLLER_BUTTON_Y, UI_B_TRIANGLE},
        {4, SDL_CONTROLLER_BUTTON_LEFTSHOULDER, UI_B_L1},
        {5, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER, UI_B_R1},
        {10, SDL_CONTROLLER_BUTTON_LEFTSTICK, 0},
        {11, SDL_CONTROLLER_BUTTON_RIGHTSTICK, 0},
        {12, SDL_CONTROLLER_BUTTON_DPAD_UP, UI_B_UP},
        {13, SDL_CONTROLLER_BUTTON_DPAD_DOWN, UI_B_DOWN},
        {14, SDL_CONTROLLER_BUTTON_DPAD_LEFT, UI_B_LEFT},
        {15, SDL_CONTROLLER_BUTTON_DPAD_RIGHT, UI_B_RIGHT},
    };
    memset(p, 0, sizeof *p);
    p->connected = 1;
    const char *nm = SDL_GameControllerName(c);
    snprintf(p->id, sizeof p->id, "%s (STANDARD GAMEPAD)", nm ? nm : "Wireless Controller");
    for (size_t i = 0; i < sizeof map / sizeof map[0]; i++)
        if (SDL_GameControllerGetButton(c, map[i].b)) {
            p->buttons[map[i].std] = 1.0f;
            *ui |= map[i].ui;
        }
    float lt = axis(c, SDL_CONTROLLER_AXIS_TRIGGERLEFT), rt = axis(c, SDL_CONTROLLER_AXIS_TRIGGERRIGHT);
    p->buttons[6] = lt > 0 ? lt : 0;
    p->buttons[7] = rt > 0 ? rt : 0;
    p->axes[0] = axis(c, SDL_CONTROLLER_AXIS_LEFTX);
    p->axes[1] = axis(c, SDL_CONTROLLER_AXIS_LEFTY);
    p->axes[2] = axis(c, SDL_CONTROLLER_AXIS_RIGHTX);
    p->axes[3] = axis(c, SDL_CONTROLLER_AXIS_RIGHTY);
    // the left stick moves through the UI too
    if (p->axes[0] < -0.55f)
        *ui |= UI_B_LEFT;
    if (p->axes[0] > 0.55f)
        *ui |= UI_B_RIGHT;
    if (p->axes[1] < -0.55f)
        *ui |= UI_B_UP;
    if (p->axes[1] > 0.55f)
        *ui |= UI_B_DOWN;
    SDL_Joystick *j = SDL_GameControllerGetJoystick(c);
    if (g_pad_log) {
        static unsigned char prev[32];
        static unsigned prev_ui;
        int nb = SDL_JoystickNumButtons(j);
        for (int b = 0; b < nb && b < 32; b++) {
            unsigned char v = SDL_JoystickGetButton(j, b);
            if (v != prev[b])
                mvmz_log("pad: raw b%d %s", b, v ? "down" : "up");
            prev[b] = v;
        }
        if (*ui != prev_ui) {
            char names[160] = "";
            for (int s = 0; s < SDL_CONTROLLER_BUTTON_MAX; s++)
                if (SDL_GameControllerGetButton(c, (SDL_GameControllerButton)s)) {
                    const char *n = SDL_GameControllerGetStringForButton((SDL_GameControllerButton)s);
                    size_t l = strlen(names);
                    snprintf(names + l, sizeof names - l, "%s%s", l ? " " : "", n ? n : "?");
                }
            mvmz_log("pad: controller buttons now [%s]", names);
            prev_ui = *ui;
        }
    }
    if (SDL_JoystickGetButton(j, PS4_RAW_OPTIONS)) {
        p->buttons[9] = 1.0f;
        *ui |= UI_B_OPTIONS;
    }
    if (SDL_JoystickGetButton(j, PS4_RAW_TOUCHPAD) || SDL_GameControllerGetButton(c, SDL_CONTROLLER_BUTTON_TOUCHPAD))
        *ui |= UI_B_TOUCHPAD, *menu = 1;
    if (p->buttons[10] && p->buttons[11])   // L3 + R3: the menu without the touchpad
        *menu = 1;
    if (g_game.confirm_circle) {
        float t = p->buttons[0];
        p->buttons[0] = p->buttons[1];
        p->buttons[1] = t;
    }
}

// Polls SDL and the controllers; updates the shared pad state. Main thread.
static void pump(void)
{
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_QUIT)
            g_quit = 1;
        else if (e.type == SDL_CONTROLLERDEVICEADDED) {
            for (int i = 0; i < 4; i++)
                if (!g_ctl[i]) {
                    g_ctl[i] = SDL_GameControllerOpen(e.cdevice.which);
                    mvmz_log("launcher: controller %d connected: %s", i, g_ctl[i] ? SDL_GameControllerName(g_ctl[i]) : SDL_GetError());
                    break;
                }
        } else if (e.type == SDL_CONTROLLERDEVICEREMOVED) {
            for (int i = 0; i < 4; i++)
                if (g_ctl[i] && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(g_ctl[i])) == e.cdevice.which) {
                    SDL_GameControllerClose(g_ctl[i]);
                    g_ctl[i] = NULL;
                    mvmz_log("launcher: controller %d disconnected", i);
                }
        }
    }
    MvmzPad now[4];
    memset(now, 0, sizeof now);
    unsigned ui = 0;
    int menu = 0;
    for (int i = 0; i < 4; i++)
        if (g_ctl[i])
            read_pad(g_ctl[i], &now[i], &ui, &menu);
    static int menu_was;
    pthread_mutex_lock(&g_pad_lock);
    memcpy(g_pads, now, sizeof now);
    g_ui_buttons = ui;
    if (menu && !menu_was)
        g_menu_req = 1;
    pthread_mutex_unlock(&g_pad_lock);
    menu_was = menu;
}

// ------------------------------------------------------------------ audio
static void audio_cb(void *ud, Uint8 *stream, int len)
{
    (void)ud;
    int frames = len / 4;
    int16_t *out = (int16_t *)stream;
    if (g_audio_mode == AUDIO_GAME && !g_audio_paused) {
        mvmz_audio_render(out, frames);
        return;
    }
    if (g_audio_mode == AUDIO_MUSIC) {
        static float buf[4096 * 2];
        float vol = g_global.music ? g_global.volume / 100.0f * 0.8f : 0;
        while (frames > 0) {
            int n = frames > 4096 ? 4096 : frames;
            memset(buf, 0, sizeof(float) * 2 * (size_t)n);
            ui_music_render(buf, n);
            for (int i = 0; i < 2 * n; i++) {
                float v = buf[i] * vol;
                v = v < -1 ? -1 : v > 1 ? 1 : v;
                *out++ = (int16_t)(v * 32767);
            }
            frames -= n;
        }
        return;
    }
    memset(stream, 0, (size_t)len);
}

// ------------------------------------------------------------------ UI I/O
static unsigned io_buttons_main(void *ud)
{
    (void)ud;
    pump();
    pthread_mutex_lock(&g_pad_lock);
    unsigned b = g_ui_buttons;
    pthread_mutex_unlock(&g_pad_lock);
    return b;
}

static unsigned io_buttons_game(void *ud)
{
    (void)ud;   // the main thread keeps pumping while the game runs
    pthread_mutex_lock(&g_pad_lock);
    unsigned b = g_ui_buttons;
    pthread_mutex_unlock(&g_pad_lock);
    return b;
}

static void io_begin(void *ud, int *w, int *h)
{
    (void)ud;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    *w = 1920;
    *h = 1080;
}

static int io_present(void *ud)
{
    (void)ud;
    mvmz_gl_present();
    return g_quit;
}

static double io_now(void *ud)
{
    (void)ud;
    return mvmz_mono_ms() / 1000.0;
}

// ------------------------------------------------------------------ game: platform callbacks (runtime thread)
// The FPS limit is timed (ps4_present): Piglet accepts swap intervals 2 and 3 but swaps on every
// vblank anyway (run 10: frames stayed at 16.7 ms with "30").
static void apply_fps_limit(void)
{
    mvmz_gl_set_swap_interval(1);
    g_swap_now = 1;
    mvmz_log("launcher: FPS limit %d (timed)", g_game.fps_limit);
}

// "When behind: slow down" allows the updates one displayed frame stands for (2 at 30 fps, 3 at 20)
static int max_updates(void)
{
    int limit = g_game.fps_limit > 0 ? g_game.fps_limit : 60;
    return g_game.slow_down ? (60 + limit - 1) / limit : 0;
}

static void apply_settings(void *ud)
{
    (void)ud;
    mvmz_audio_set_master(g_global.volume / 100.0);
    g_js->set_max_updates(max_updates());
    static int fps_applied;
    if (fps_applied != g_game.fps_limit) {
        fps_applied = g_game.fps_limit;
        apply_fps_limit();
    }
}

static void overlay(void *ud)
{
    (void)ud;
    if (g_menu_req) {
        g_menu_req = 0;
        double t0 = mvmz_mono_ms();
        g_audio_paused = 1;
        UiMenu m;
        memset(&m, 0, sizeof m);
        m.title = g_title;
        m.engine = g_engine;
        m.frame_tex = g_js->webgl_shown_frame(&m.frame_w, &m.frame_h);
        m.engines = N_ENGINES > 1;
        m.engine_now = g_js->name;
#ifdef MVMZ_DUAL_ENGINE
        m.jit_state = g_jit_retry_asked ? UI_JIT_RETRY : g_jit_ok == 1 ? UI_JIT_PASSED : UI_JIT_FAILED;
        m.jit_retry = retry_jit_check;
#endif
        m.frame_flip = 1;
        m.global = &g_global;
        m.game = &g_game;
        m.game_folder = g_folder;
        m.apply = apply_settings;
        UiIO io = {io_buttons_game, io_begin, io_present, io_now, NULL};
        int r = ui_menu_run(&io, &m);
        g_audio_paused = 0;
        g_menu_req = 0;   // the touchpad press that closed it
        g_pad_block = 1;
        g_js->pause_clock(mvmz_mono_ms() - t0);
        mvmz_log("launcher: menu closed after %.1f s: %s", (mvmz_mono_ms() - t0) / 1000,
                 r == UI_MENU_RESUME ? "resume" : r == UI_MENU_QUIT_TO_LIST ? "quit to the game list" : "quit");
        if (r != UI_MENU_RESUME) {
            g_after = r;
            g_quit = 1;
        }
        glBindFramebuffer(GL_FRAMEBUFFER, 0);
    }
    if (g_global.fps_corner != UI_FPS_OFF) {
        ui_begin(1920, 1080);
        ui_fps_counter(g_global.fps_corner, g_fps, g_frame_ms);
        ui_end();
        ui_text_cache_trim();
    }
}

static double ps4_present(void)
{
    double t0 = mvmz_mono_ms();
    g_js->webgl_present_ex(1920, 1080, g_global.screen, overlay, NULL);
    if (g_game.fps_limit < 60) {
        // timed FPS limit: wait until shortly before the vblank we want, then swap on it
        double period = 1000.0 / 60 * (60 / g_game.fps_limit);
        double until = g_last_swap + period - 1000.0 / 60 + 4;
        while (mvmz_mono_ms() < until)
            usleep(1000);
    }
    else if (g_late_swap && g_last_swap > 0) {
        // vsync, unless this frame has already missed its vblank: then swap at once (may tear)
        // instead of holding it to the next one (a 17 ms frame would cost 33 ms)
        int want = mvmz_mono_ms() - g_last_swap > 16.2 ? 0 : 1;
        if (want != g_swap_now && SDL_GL_SetSwapInterval(want) == 0)
            g_swap_now = want;
    }
    mvmz_gl_present();
    double now = mvmz_mono_ms();
    if (g_last_swap > 0)
        g_frame_ms = now - g_last_swap;
    g_last_swap = now;
    g_fps_frames++;
    if (now - g_fps_t0 >= 500) {
        g_fps = g_fps_frames * 1000.0 / (now - g_fps_t0);
        g_fps_frames = 0;
        g_fps_t0 = now;
    }
    return now - t0;
}

static int ps4_poll(void)
{
    return g_quit;
}

static void ps4_pads(MvmzPad pads[4])
{
    pthread_mutex_lock(&g_pad_lock);
    memcpy(pads, g_pads, sizeof g_pads);
    pthread_mutex_unlock(&g_pad_lock);
    if (!g_pad_block)
        return;
    int any = 0;
    for (int i = 0; i < 4; i++)
        for (int b = 0; b < 17; b++)
            any |= pads[i].buttons[b] > 0;
    if (!any) {
        g_pad_block = 0;
        return;
    }
    for (int i = 0; i < 4; i++)
        memset(pads[i].buttons, 0, sizeof pads[i].buttons);
}

// The engine for this game: launch.txt "engine", else the game's setting, else the global one;
// "auto" is JSC when the JIT works. JSC never runs without its JIT (it would be slower than
// QuickJS): the start-up probe and then JSC's own check (it turns its JIT off when it cannot
// reserve executable memory) must both say yes, else QuickJS runs and the log says why.
static void choose_engine(void)
{
    int want = g_launch_engine >= 0 ? g_launch_engine : g_game.engine != UI_ENGINE_AUTO ? g_game.engine : g_global.engine;
    const char *why = g_launch_engine >= 0 ? "launch.txt" : g_game.engine != UI_ENGINE_AUTO ? "this game's setting"
                      : g_global.engine != UI_ENGINE_AUTO                            ? "the global setting"
                                                                                     : "auto";
    g_js = &mvmz_engine_quickjs;
#ifdef MVMZ_DUAL_ENGINE
    if (want != UI_ENGINE_QUICKJS) {
        if (g_jit_ok != 1) {
            mvmz_log("launcher: engine QuickJS (%s asks for %s, but JIT code cannot run here)", why,
                     want == UI_ENGINE_JSC ? "JavaScriptCore" : "auto");
            if (want == UI_ENGINE_JSC)
                mvmz_ps4_notify("mvmz: no JIT on this system: running QuickJS");
            return;
        }
        g_js = &mvmz_engine_jsc;   // runtime_thread checks JSC's JIT before it runs (jsc_check)
        mvmz_log("launcher: engine JavaScriptCore (%s; JIT code runs here)", why);
        return;
    }
    mvmz_log("launcher: engine QuickJS (%s)", why);
#else
    mvmz_log("launcher: engine QuickJS (the only one in this build%s)", want == UI_ENGINE_JSC ? "; JavaScriptCore asked for" : "");
    (void)why;
#endif
}

static int runtime_thread(void *arg)
{
    (void)arg;
#ifdef MVMZ_DUAL_ENGINE
    if (g_js == &mvmz_engine_jsc) {
        // JSC initializes on the thread that will run it (it takes the thread it starts on as its
        // main thread); it turns its JIT off if it cannot reserve its executable memory
        double t0 = mvmz_mono_ms();
        if (mvmz_engine_jsc.jit_available()) {
            mvmz_log("launcher: JavaScriptCore's JIT is on (JSC initialized in %.0f ms)", mvmz_mono_ms() - t0);
            setenv("MVMZ_TRIAL_SPREAD", "1", 0);   // docs/JSC-STUDY.md §14.2: 2 DFG threads, game thread alone
            jsc_cpus_setup();
        } else {
            mvmz_log("launcher: engine QuickJS after all (JavaScriptCore turned its JIT off: no executable memory for it)");
            g_js->audio_set_device(0);
            g_js = &mvmz_engine_quickjs;
            g_js->set_max_updates(max_updates());
            g_js->audio_set_device(g_audio_mode == AUDIO_GAME);
        }
    }
#endif
    if (mvmz_gl_make_current() != 0) {
        mvmz_log("launcher: no GL context on the runtime thread");
        g_done = 1;
        return 1;
    }
    apply_fps_limit();
    MvmzPlatform pf = {ps4_present, ps4_poll, 1, ps4_pads};
    g_rc = g_js->run(&g_cfg, &pf);
    mvmz_gl_release_current();
    g_done = 1;
    return g_rc;
}

// ------------------------------------------------------------------ start-up
static int has_index(const char *folder)
{
    char path[600], idx[1024];
    snprintf(path, sizeof path, GAMES "/%s", folder);
    return !strchr(folder, '/') && !strchr(folder, '\\') && strcmp(folder, "..") && strcmp(folder, ".") &&
           mvmz_runtime_find_index(path, idx, sizeof idx) == 0;
}

// launch.txt (test runs): the folder name it holds, if that is a game. Optional lines after it:
//   test <file.js>   a test script (the PC's --test; window.__mvmzTest), e.g. tools/bench/mz-bench.js
//   virtual-clock    the clock advances exactly 1/60 s per frame (the PC's --virtual-clock)
//   shots            the test script's shot(name) writes /data/mvmz-ps4/shots/<game>-<engine>/<name>.png
//   gl-time          add up the time spent in WebGL methods (MVMZ_GL_TIME=1 on the PC)
//   pgl-buffers N    Piglet config field 0x5C (SDL sets 2; perhaps the display buffer count)
//   pad-log          log every raw controller button change and the SDL buttons it maps to
//   vsync-strict     every frame waits for a vblank (default: a late frame at 60 fps swaps at once)
//   gc auto          QuickJS's own collection rule (default: policy "scene", runtime.h)
//   upload-log KB    log each texture upload from an image or canvas of at least KB (and its file)
//   jit-bench        before the game: interpreter vs template JIT vs native C (spike/jitbench.c);
//                    only when the JIT check passes
//   mem-probe        after the last game: how the kernel hands out memory (memstat.c)
//   mem-limit        after the last game (and the probe): map and touch memory until the kernel
//                    refuses, to find what the process really gets (memstat.c); may end the app
//   mi <name> <n>    a mimalloc option, e.g. "mi purge_delay 0" (alloc_check.c lists the names)
//   env <NAME> <v>   an environment variable for the run, e.g. "env JSC_forceRAMSize 1073741824"
//                    (JSC reads its JSC_<option> variables when the engine starts)
//   then <game>      when this game's test script ends, run <game> next with the same options: the
//                    app rewrites launch.txt (first line <game>, a "queued" line) and restarts, so
//                    each game starts in a fresh process; after the last one launch.txt is renamed
//                    to launch.txt.off and the app opens on the game list again
//   then@<engine> <game>  the same with that engine for that run (auto, quickjs, jsc): one queue can
//                    run a game on both engines ("run-engine" in the rewritten file carries it)
//   engine <e>       the JS engine for the run (auto, quickjs, jsc): else the settings decide; JSC
//                    needs the start-up JIT probe to pass, else QuickJS runs (and the log says so)
//   (launch-next.txt: when the last game of a queue ends, it becomes launch.txt and the app restarts:
//                    a second queue, e.g. with another test script)
//   swap-probe       before the game: frames with a fixed CPU load (10, 15, 17, 20 ms), the frame
//                    rate each gets through the swap (does a frame just over 16.7 ms drop to 30?)
// Read before the GL starts (pgl-buffers); the game line is checked once the games are known.
static char g_launch_game[256];
static char g_test_script[256];
static int g_launch_virtual_clock, g_launch_shots;
static char g_shot_dir[600];
static int g_swap_probe, g_jit_bench, g_mem_probe, g_mem_limit;
// launch.txt queue: the option lines to keep, the games still to run, and whether this run came
// from a queue
static char g_opts[16][256], g_then[8][256];
static int g_then_engine[8];   // then@<engine>: UI_ENGINE_*, -1 none
static int g_opts_n, g_then_n, g_queued;
static void read_launch_file(void)
{
    FILE *f = fopen(MVMZ_PS4_DATA "/launch.txt", "rb");
    if (!f)
        return;
    char line[256] = "", opt[256];
    int run_engine = -1;
    if (mvmz_read_line(f, line, sizeof line) == 1)
        mvmz_log("launcher: launch.txt: the game line is over %d bytes: no game", (int)sizeof line - 1);
    for (size_t n = strlen(line); n && (line[n - 1] == ' ' || line[n - 1] == '/');)
        line[--n] = 0;
    snprintf(g_launch_game, sizeof g_launch_game, "%s", line);
    for (int r; (r = mvmz_read_line(f, opt, sizeof opt)) >= 0;) {
        if (r) {   // skipped whole: its tail would read as an option of its own
            mvmz_log("launcher: launch.txt: a line over %d bytes skipped", (int)sizeof opt - 1);
            continue;
        }
        if (!strncmp(opt, "then ", 5) && opt[5]) {
            if (g_then_n < 8) {
                g_then_engine[g_then_n] = -1;
                snprintf(g_then[g_then_n++], sizeof g_then[0], "%s", opt + 5);
            }
            continue;
        }
        if (!strncmp(opt, "then@", 5) && strchr(opt + 5, ' ') && strchr(opt + 5, ' ')[1]) {
            if (g_then_n < 8) {
                char key[16];
                snprintf(key, sizeof key, "%.*s", (int)strcspn(opt + 5, " "), opt + 5);
                int e = ui_engine_from_key(key);
                if (e < 0) {   // a typo: not run on some other engine than the one asked
                    mvmz_log("launcher: launch.txt: unknown engine in \"%s\": line skipped (auto, quickjs or jsc)", opt);
                    continue;
                }
                g_then_engine[g_then_n] = e;
                snprintf(g_then[g_then_n++], sizeof g_then[0], "%s", strchr(opt + 5, ' ') + 1);
            }
            continue;
        }
        if (!strncmp(opt, "run-engine ", 11)) {   // this run's then@<engine> (not kept for the next)
            run_engine = ui_engine_from_key(opt + 11);
            if (run_engine < 0)
                mvmz_log("launcher: launch.txt: unknown engine in \"%s\": the settings decide", opt);
            continue;
        }
        if (!strcmp(opt, "queued")) {
            g_queued = 1;
            continue;
        }
        if (opt[0] && g_opts_n < 16)
            snprintf(g_opts[g_opts_n++], sizeof g_opts[0], "%s", opt);
        if (!strncmp(opt, "test ", 5) && opt[5]) {
            snprintf(g_test_script, sizeof g_test_script, "%s", opt + 5);
            mvmz_log("launcher: launch.txt: test script %s", g_test_script);
        } else if (!strcmp(opt, "shots")) {
            g_launch_shots = 1;
        } else if (!strcmp(opt, "virtual-clock")) {
            g_launch_virtual_clock = 1;
            mvmz_log("launcher: launch.txt: virtual clock");
        } else if (!strcmp(opt, "gl-time")) {
            for (int e = 0; e < N_ENGINES; e++)
                k_engines[e]->webgl_set_time(1);
            mvmz_log("launcher: launch.txt: timing WebGL methods");
        } else if (!strncmp(opt, "pgl-buffers ", 12) && atoi(opt + 12) > 0) {
            SDL_SetHint("SDL_PS4_PIGLET_UNK5C", opt + 12);
            mvmz_log("launcher: launch.txt: Piglet config 0x5C = %d", atoi(opt + 12));
        } else if (!strcmp(opt, "swap-probe")) {
            g_swap_probe = 1;
        } else if (!strcmp(opt, "pad-log")) {
            g_pad_log = 1;
            mvmz_log("launcher: launch.txt: logging controller buttons");
        } else if (!strcmp(opt, "late-swap") || !strcmp(opt, "gc scene")) {
            // the defaults since run 12; accepted so older launch.txt files still work
        } else if (!strcmp(opt, "vsync-strict")) {
            g_late_swap = 0;
            mvmz_log("launcher: launch.txt: every frame waits for a vblank (late frames hold to the next one)");
        } else if (!strcmp(opt, "gc auto")) {
            for (int e = 0; e < N_ENGINES; e++)
                k_engines[e]->set_gc_policy(MVMZ_GC_AUTO);
            mvmz_log("launcher: launch.txt: QuickJS's own collection rule");
        } else if (!strncmp(opt, "upload-log ", 11) && atof(opt + 11) > 0) {
            for (int e = 0; e < N_ENGINES; e++)
                k_engines[e]->webgl_set_upload_log(atof(opt + 11));
            mvmz_log("launcher: launch.txt: logging uploads of %s KB and more", opt + 11);
        } else if (!strncmp(opt, "engine ", 7)) {
            int e = ui_engine_from_key(opt + 7);
            if (e < 0) {
                mvmz_log("launcher: launch.txt: unknown engine in \"%s\": the settings decide (auto, quickjs or jsc)", opt);
            } else {
                g_launch_engine = e;
                mvmz_log("launcher: launch.txt: engine %s", ui_engine_keys[g_launch_engine]);
            }
        } else if (!strcmp(opt, "jit-bench")) {
            g_jit_bench = 1;
        } else if (!strcmp(opt, "mem-probe")) {
            g_mem_probe = 1;
        } else if (!strcmp(opt, "mem-limit")) {
            g_mem_limit = 1;
        } else if (!strncmp(opt, "env ", 4) && strchr(opt + 4, ' ')) {
            char name[64];
            snprintf(name, sizeof name, "%.*s", (int)strcspn(opt + 4, " "), opt + 4);
            setenv(name, strchr(opt + 4, ' ') + 1, 1);
            mvmz_log("launcher: launch.txt: %s=%s", name, getenv(name));
        } else if (!strncmp(opt, "mi ", 3) && strchr(opt + 3, ' ')) {
            char name[64];
            snprintf(name, sizeof name, "%.*s", (int)strcspn(opt + 3, " "), opt + 3);
            mvmz_ps4_mi_option(name, strchr(opt + 3, ' ') + 1);
        } else if (opt[0])
            mvmz_log("launcher: launch.txt: unknown line \"%s\"", opt);
    }
    fclose(f);
    if (run_engine >= 0) {
        g_launch_engine = run_engine;
        mvmz_log("launcher: launch.txt: engine %s for this run of the queue", ui_engine_keys[run_engine]);
    }
}

static int launch_file(char *name, size_t sz)
{
    if (!g_launch_game[0])
        return -1;
    if (has_index(g_launch_game)) {
        snprintf(name, sz, "%s", g_launch_game);
        mvmz_log("launcher: launch.txt names %s", name);
        return 0;
    }
    mvmz_log("launcher: launch.txt names \"%s\", which is not a game folder in " GAMES, g_launch_game);
    g_test_script[0] = 0;   // the picker's choice runs as usual
    return -1;
}

// launch.txt swap-probe: for each CPU load, 120 frames of (spin, clear, present); the swap decides
// the frame rate. Double buffering with vsync: any load over 16.7 ms gives 30 fps.
// Frames with a fixed CPU load through the swap, for each swap interval: 1 (vsync: run 8 showed
// 17 ms frames held to 30 fps, with 2 and with 3 Piglet buffers), 0 (no vsync, may tear) and
// -1 (adaptive: vsync unless the frame is late). The game sets its own interval afterwards.
static void swap_probe(void)
{
    static const double loads[] = {0, 10, 15, 16, 17, 18, 20, 25};
    static const int intervals[] = {1, 0, -1};
    for (int v = 0; v < (int)(sizeof intervals / sizeof intervals[0]); v++) {
        if (SDL_GL_SetSwapInterval(intervals[v]) != 0) {
            mvmz_log("swap-probe: swap interval %d refused: %s", intervals[v], SDL_GetError());
            continue;
        }
        for (int i = 0; i < (int)(sizeof loads / sizeof loads[0]); i++) {
            double d[120];
            double prev = mvmz_mono_ms();
            for (int k = 0; k < 120; k++) {
                double t0 = mvmz_mono_ms();
                while (mvmz_mono_ms() - t0 < loads[i]) {
                }
                glClearColor((float)(k & 1) * 0.1f, 0, 0, 1);
                glClear(GL_COLOR_BUFFER_BIT);
                mvmz_gl_present();
                double now = mvmz_mono_ms();
                d[k] = now - prev;
                prev = now;
            }
            double sum = 0, mx = 0;
            int over = 0;
            for (int k = 20; k < 120; k++) {   // the first frames settle
                sum += d[k];
                if (d[k] > mx)
                    mx = d[k];
                over += d[k] > 25;
            }
            mvmz_log("swap-probe: interval %2d, load %4.1f ms -> %5.1f fps (frame mean %.2f ms, max %.2f, %d of 100 over "
                     "25 ms)",
                     intervals[v], loads[i], 1000.0 * 100 / sum, sum / 100, mx, over);
        }
    }
    SDL_GL_SetSwapInterval(1);
}

static int run_picker(void)
{
    g_audio_mode = AUDIO_MUSIC;
    ui_music_init((unsigned)mvmz_mono_ms());
    UiIO io = {io_buttons_main, io_begin, io_present, io_now, NULL};
    int r = ui_picker_run(&io, GAMES, g_folder, sizeof g_folder);
    g_audio_mode = AUDIO_SILENT;
    return r;
}

static void show_error(void)
{
    char tail[2400];
    mvmz_log_tail(tail, sizeof tail, 10, "STATS");
    char head[256];
    // the first line that looks like an error becomes the headline
    const char *e = strstr(tail, "Error");
    if (e) {
        const char *ls = e;
        while (ls > tail && ls[-1] != '\n')
            ls--;
        const char *le = strchr(e, '\n');
        size_t n = le ? (size_t)(le - ls) : strlen(ls);
        snprintf(head, sizeof head, "%.*s", (int)(n < sizeof head - 1 ? n : sizeof head - 1), ls);
    } else
        snprintf(head, sizeof head, "%s (exit code %d)", g_title, g_rc);
    UiIO io = {io_buttons_main, io_begin, io_present, io_now, NULL};
    ui_error_screen(&io, head, tail);
}

static void stats_mem(void)
{
    mvmz_ps4_mem_line("STATS mem: ");
}

int mvmz_app_main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    mvmz_log_open(MVMZ_PS4_DATA "/log.txt");
    mvmz_log("launcher: ---- start ---- mvmz-ps4 v%s", MVMZ_VERSION);
    mvmz_ps4_mem_budget("app start");
    if (mvmz_ps4_alloc_check("/app0/eboot.bin") != 0) {
        // memory from a second allocator freed by mimalloc (or the reverse) corrupts the heap: a
        // build that fails this must not run games
        mvmz_ps4_notify("mvmz: allocator check failed: the app stops (see /data/mvmz-ps4/log.txt)");
        mvmz_log("launcher: allocator check failed: stopping");
        mvmz_log_open(NULL);
        return 1;
    }
    mvmz_stats_mem_hook = stats_mem;
    mkdir(GAMES, 0777);
    mkdir(MVMZ_PS4_DATA "/user", 0777);
    ui_settings_root(MVMZ_PS4_DATA);
    ui_global_load(&g_global);

    // GC policy "scene" (runtime.h): run 9 removed the 49-108 ms collections from play; launch.txt
    // "gc auto" restores QuickJS's own rule
    for (int e = 0; e < N_ENGINES; e++)
        k_engines[e]->set_gc_policy(MVMZ_GC_SCENE);
    read_launch_file();   // before the GL starts: pgl-buffers sets an SDL hint for Piglet's config
    SDL_Init(SDL_INIT_GAMECONTROLLER | SDL_INIT_AUDIO);
    MvmzGlConfig gl = {1920, 1080, 1};
    g_have_gl = mvmz_gl_create(&gl) == 0;
    if (!g_have_gl) {
        mvmz_ps4_notify("mvmz: no GL (shader compiler modules missing? see /data/mvmz-ps4/log.txt)");
        mvmz_log_open(NULL);
        return 1;
    }
    {
        // Piglet's config as it took it (the SDL patch logs it to klog only)
        extern bool scePigletGetConfigurationVSH(void *out_config);
        uint32_t pc[0x88 / 4] = {0x88};
        if (scePigletGetConfigurationVSH(pc))
            mvmz_log("launcher: Piglet config 0x5C = %u", pc[0x5C / 4]);
    }
    mvmz_ps4_mem_budget("GL ready");
#ifdef MVMZ_DUAL_ENGINE
    {
        int pr = mvmz_jit_probe(MVMZ_PS4_DATA);
        g_jit_ok = pr == MVMZ_JIT_PASSED;
        if (pr == MVMZ_JIT_FAILED_NOW)
            mvmz_ps4_notify("mvmz: this system refused JIT code: games run on QuickJS");
    }
#endif
    if (g_jit_bench) {
        // RWX code: only where the probe (and its marker) says it runs, or a system that kills JIT
        // code would end the app at every start while the line stays in launch.txt
        if (g_jit_ok < 0)   // a QuickJS-only build: the probe runs for the bench alone
            g_jit_ok = mvmz_jit_probe(MVMZ_PS4_DATA) == MVMZ_JIT_PASSED;
        if (g_jit_ok == 1)
            jitbench_run();
        else
            mvmz_log("launcher: jit-bench skipped: the JIT check did not pass");
    }
    if (g_swap_probe)
        swap_probe();
    if (ui_fonts_load("/app0/fonts") != 0 || ui_init() != 0)
        mvmz_log("launcher: UI fonts or shaders missing: the picker cannot draw text");

    SDL_AudioSpec want, have;
    memset(&want, 0, sizeof want);
    want.freq = MVMZ_AUDIO_RATE;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = 512;
    want.callback = audio_cb;
    SDL_AudioDeviceID dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    if (dev) {
        SDL_PauseAudioDevice(dev, 0);
        mvmz_log("launcher: audio device %d Hz, %d channels, %d frames per call", have.freq, have.channels, have.samples);
    } else
        mvmz_log("launcher: no audio device: %s", SDL_GetError());

    int picker = mvmz_file_exists(MARKER) == 1;
    if (picker)
        remove(MARKER);
    // boot splash on a cold start only: "Quit to game list" leaves the marker before the restart
    ui_picker_splash(!picker);
    ui_picker_logo("/app0/logo.png");   // packed only when assets/logo.png exists
    if (picker || launch_file(g_folder, sizeof g_folder) != 0) {
        if (run_picker() != 0) {
            mvmz_log("launcher: quit from the picker");
            goto quit;
        }
    }

    // ---- the game
    ui_game_info(GAMES, g_folder, g_title, sizeof g_title, &g_engine);
    ui_game_load(g_folder, &g_game);
    static char game_dir[512], user_dir[512], storage[600];
    snprintf(game_dir, sizeof game_dir, GAMES "/%s", g_folder);
    snprintf(user_dir, sizeof user_dir, MVMZ_PS4_DATA "/user/%s", g_folder);
    snprintf(storage, sizeof storage, "%s/localStorage.json", user_dir);
    mkdir(user_dir, 0777);
    memset(&g_cfg, 0, sizeof g_cfg);
    g_cfg.game_dir = game_dir;
    g_cfg.user_dir = user_dir;
    g_cfg.storage_file = storage;
    g_cfg.strres = g_game.strres;
    if (!g_game.strres)
        mvmz_log("launcher: string resolver off for this game (settings)");
    g_cfg.stats_interval = 5;
    if (g_test_script[0] && !picker) {
        g_cfg.test_scripts[0] = g_test_script;
        g_cfg.virtual_clock = g_launch_virtual_clock;
    }
    mvmz_log("launcher: game %s (%s), user folder %s, FPS limit %d, confirm %s, when behind %s", game_dir,
             g_engine == 'Z' ? "MZ" : "MV", user_dir, g_game.fps_limit, g_game.confirm_circle ? "circle" : "cross",
             g_game.slow_down ? "slow down" : "catch up");
    choose_engine();
    if (g_cfg.test_scripts[0] && g_launch_shots) {   // the engine may still fall back on the game thread: named as chosen here
        snprintf(g_shot_dir, sizeof g_shot_dir, MVMZ_PS4_DATA "/shots/%s-%s", g_folder, g_js->name);
        mkdir(MVMZ_PS4_DATA "/shots", 0777);
        mkdir(g_shot_dir, 0777);
        g_cfg.shot_dir = g_shot_dir;
        mvmz_log("launcher: launch.txt: screenshots to %s", g_shot_dir);
    }
    mvmz_audio_set_master(g_global.volume / 100.0);
    g_js->set_max_updates(max_updates());
    if (dev) {
        g_js->audio_set_device(1);
        g_audio_mode = AUDIO_GAME;
    }
    mvmz_gl_release_current();
    SDL_Thread *t = SDL_CreateThreadWithStackSize(runtime_thread, "runtime", 16 * 1024 * 1024, NULL);
    if (!t) {
        mvmz_log("launcher: cannot create the runtime thread: %s", SDL_GetError());
        g_done = 1;
    }
    while (!g_done) {
        pump();
        SDL_Delay(4);
    }
    if (t)
        SDL_WaitThread(t, NULL);
    g_audio_mode = AUDIO_SILENT;
    mvmz_gl_make_current();
    mvmz_log("launcher: runtime ended with %d", g_rc);
    mvmz_ps4_mem_report_peak("game end");
    mvmz_ps4_mi_report("game end");
    int failed = g_rc != 0 && g_after == UI_MENU_RESUME && !g_quit;
    if (g_test_script[0] && !picker && g_after == UI_MENU_RESUME && (g_then_n || g_queued)) {
        if (g_then_n) {   // the next game of the queue, in a fresh process
            FILE *f = fopen(MVMZ_PS4_DATA "/launch.txt", "wb");
            if (f) {
                fprintf(f, "%s\nqueued\n", g_then[0]);
                if (g_then_engine[0] >= 0)
                    fprintf(f, "run-engine %s\n", ui_engine_keys[g_then_engine[0]]);
                for (int i = 0; i < g_opts_n; i++)
                    fprintf(f, "%s\n", g_opts[i]);
                for (int i = 1; i < g_then_n; i++) {
                    if (g_then_engine[i] >= 0)
                        fprintf(f, "then@%s %s\n", ui_engine_keys[g_then_engine[i]], g_then[i]);
                    else
                        fprintf(f, "then %s\n", g_then[i]);
                }
                fclose(f);
                mvmz_log("launcher: queue: %s next", g_then[0]);
                if (dev)
                    SDL_CloseAudioDevice(dev);
                mvmz_gl_destroy();
                mvmz_log_open(NULL);
                mvmz_ps4_relaunch();   // returns only if it failed
                mvmz_log_open(MVMZ_PS4_DATA "/log.txt");
                mvmz_log("launcher: queue: could not restart");
                mvmz_log_open(NULL);
                return g_rc;
            }
        } else {   // the last one: the next queue (launch-next.txt), else back to the game list
            rename(MVMZ_PS4_DATA "/launch.txt", MVMZ_PS4_DATA "/launch.txt.off");
            if (mvmz_file_exists(MVMZ_PS4_DATA "/launch-next.txt") == 1 &&
                rename(MVMZ_PS4_DATA "/launch-next.txt", MVMZ_PS4_DATA "/launch.txt") == 0) {
                mvmz_log("launcher: queue done; launch-next.txt is the next launch.txt");
                if (dev)
                    SDL_CloseAudioDevice(dev);
                mvmz_gl_destroy();
                mvmz_log_open(NULL);
                mvmz_ps4_relaunch();   // returns only if it failed
                mvmz_log_open(MVMZ_PS4_DATA "/log.txt");
                mvmz_log("launcher: queue: could not restart");
                mvmz_log_open(NULL);
                return g_rc;
            }
            mvmz_log("launcher: queue done, launch.txt renamed to launch.txt.off");
        }
    }
    // after the peaks are logged and after the last game of a queue has renamed launch.txt (the
    // limit test may end the app; a queue that continues has relaunched above)
    if (g_mem_probe)
        mvmz_ps4_mem_probe();
    if (g_mem_limit)
        mvmz_ps4_mem_limit();
    if (failed)
        show_error();   // a game that stopped by itself with an error: show why, then the list
    if (g_after == UI_MENU_QUIT_TO_LIST || failed) {
        FILE *f = fopen(MARKER, "wb");
        if (f)
            fclose(f);
        if (dev)
            SDL_CloseAudioDevice(dev);
        mvmz_gl_destroy();
        mvmz_log_open(NULL);
        mvmz_ps4_relaunch();   // returns only if it failed
        mvmz_log_open(MVMZ_PS4_DATA "/log.txt");
        mvmz_ps4_notify("mvmz: could not restart; open the app again for the game list");
        mvmz_log_open(NULL);
        return 0;
    }

quit:
    if (dev) {
        SDL_CloseAudioDevice(dev);
        g_js->audio_set_device(0);
    }
    for (int i = 0; i < 4; i++)
        if (g_ctl[i])
            SDL_GameControllerClose(g_ctl[i]);
    mvmz_gl_destroy();
    mvmz_log_open(NULL);
    return g_rc == 0 || g_after != UI_MENU_RESUME ? 0 : g_rc;
}
