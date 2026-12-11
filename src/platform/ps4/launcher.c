// PS4 app: runs one MV/MZ game on the runtime (src/js/runtime.c) until it quits. Until the game
// picker exists (Phase 4): the game named in /data/mvmz-ps4/launch.txt (a folder name in
// games/), else the first folder in /data/mvmz-ps4/games (by name) that holds index.html or
// www/index.html.
//
// Everything written stays inside /data/mvmz-ps4: the game's own folder (MV/MZ saves go to
// save/ next to index.html, as in the Windows build), the game's user folder
// /data/mvmz-ps4/user/<game> (drive C: of its Windows paths, localStorage.json) and the log
// (/data/mvmz-ps4/log.txt, appended to, and klog).
//
// Threads, as in mkxp-z: the main thread owns SDL (events, controllers) and samples the pads;
// the runtime runs on a thread with a 16 MB stack that takes the GL context over (QuickJS may use
// 4 MB of stack; the main thread has 2 MB). Audio: an SDL device at 48 kHz pulls the mixer.
#include <dirent.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include <SDL.h>

#include "audio/audio_js.h"
#include "audio/mixer.h"
#include "gl/glctx.h"
#include "host/clock.h"
#include "host/log.h"
#include "js/runtime.h"
#include "platform/ps4/ps4.h"
#include "webgl/webgl.h"

static pthread_mutex_t g_pad_lock = PTHREAD_MUTEX_INITIALIZER;
static MvmzPad g_pads[4];
static volatile int g_quit, g_done;
static int g_have_gl, g_paced;
static MvmzRuntimeConfig g_cfg;
static int g_rc = 1;

// ------------------------------------------------------------------ game choice
static int has_index(const char *dir)
{
    char idx[1024];
    return mvmz_runtime_find_index(dir, idx, sizeof idx) == 0;
}

static int cmp_name(const void *a, const void *b)
{
    return strcmp(*(char *const *)a, *(char *const *)b);
}

// Fills name (folder in games/); 0 if found.
static int pick_game(char *name, size_t sz)
{
    char path[600];
    FILE *f = fopen(MVMZ_PS4_DATA "/launch.txt", "rb");
    if (f) {
        char line[256] = "";
        if (fgets(line, sizeof line, f)) {
            size_t n = strcspn(line, "\r\n");
            line[n] = 0;
            while (n && (line[n - 1] == ' ' || line[n - 1] == '/'))
                line[--n] = 0;
        }
        fclose(f);
        snprintf(path, sizeof path, MVMZ_PS4_DATA "/games/%s", line);
        if (line[0] && !strchr(line, '/') && strcmp(line, "..") && has_index(path)) {
            snprintf(name, sz, "%s", line);
            mvmz_log("launcher: launch.txt names %s", name);
            return 0;
        }
        mvmz_log("launcher: launch.txt names \"%s\", which is not a game folder in " MVMZ_PS4_DATA "/games", line);
    }
    DIR *d = opendir(MVMZ_PS4_DATA "/games");
    if (!d)
        return -1;
    char *names[256];
    int n = 0;
    struct dirent *de;
    while ((de = readdir(d)) && n < 256)
        if (de->d_name[0] != '.')
            names[n++] = strdup(de->d_name);
    closedir(d);
    qsort(names, (size_t)n, sizeof *names, cmp_name);
    int found = -1;
    for (int i = 0; i < n; i++) {
        snprintf(path, sizeof path, MVMZ_PS4_DATA "/games/%s", names[i]);
        int ok = has_index(path);
        mvmz_log("launcher: games/%s%s", names[i], ok ? "" : " (no index.html: not a game)");
        if (ok && found < 0) {
            snprintf(name, sz, "%s", names[i]);
            found = 0;
        }
    }
    for (int i = 0; i < n; i++)
        free(names[i]);
    return found;
}

// ------------------------------------------------------------------ platform callbacks (runtime thread)
static double ps4_present(void)
{
    double t0 = mvmz_mono_ms();
    mvmz_webgl_present(1920, 1080);
    mvmz_gl_present();
    return mvmz_mono_ms() - t0;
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
}

static int runtime_thread(void *arg)
{
    (void)arg;
    if (!g_have_gl || mvmz_gl_make_current() != 0) {
        mvmz_log("launcher: no GL context on the runtime thread");
        g_done = 1;
        return 1;
    }
    g_paced = mvmz_gl_set_swap_interval(1) == 0;
    MvmzPlatform pf = {ps4_present, ps4_poll, g_paced, ps4_pads};
    g_rc = mvmz_runtime_run(&g_cfg, &pf);
    mvmz_gl_release_current();
    g_done = 1;
    return g_rc;
}

// ------------------------------------------------------------------ main thread: SDL, pads, audio
static void audio_cb(void *ud, Uint8 *stream, int len)
{
    (void)ud;
    mvmz_audio_render((int16_t *)stream, len / 4);
}

static float axis(SDL_GameController *c, SDL_GameControllerAxis a)
{
    float v = SDL_GameControllerGetAxis(c, a) / 32767.0f;
    return v < -1 ? -1 : v > 1 ? 1 : v;
}

// SDL game controller -> W3C standard mapping (buttons 0-16, axes 0-3). Cross is button 0 (MV/MZ:
// OK), circle 1 (cancel), square 2 (shift), triangle 3 (menu), L1/R1 4/5 (page up/down).
static void read_pad(SDL_GameController *c, MvmzPad *p)
{
    static const struct {
        int std;
        SDL_GameControllerButton b;
    } map[] = {
        {0, SDL_CONTROLLER_BUTTON_A},          {1, SDL_CONTROLLER_BUTTON_B},
        {2, SDL_CONTROLLER_BUTTON_X},          {3, SDL_CONTROLLER_BUTTON_Y},
        {4, SDL_CONTROLLER_BUTTON_LEFTSHOULDER}, {5, SDL_CONTROLLER_BUTTON_RIGHTSHOULDER},
        {8, SDL_CONTROLLER_BUTTON_BACK},       {9, SDL_CONTROLLER_BUTTON_START},
        {10, SDL_CONTROLLER_BUTTON_LEFTSTICK}, {11, SDL_CONTROLLER_BUTTON_RIGHTSTICK},
        {12, SDL_CONTROLLER_BUTTON_DPAD_UP},   {13, SDL_CONTROLLER_BUTTON_DPAD_DOWN},
        {14, SDL_CONTROLLER_BUTTON_DPAD_LEFT}, {15, SDL_CONTROLLER_BUTTON_DPAD_RIGHT},
    };
    memset(p, 0, sizeof *p);
    p->connected = 1;
    const char *nm = SDL_GameControllerName(c);
    snprintf(p->id, sizeof p->id, "%s (STANDARD GAMEPAD)", nm ? nm : "Wireless Controller");
    for (size_t i = 0; i < sizeof map / sizeof map[0]; i++)
        p->buttons[map[i].std] = SDL_GameControllerGetButton(c, map[i].b) ? 1.0f : 0.0f;
    float lt = axis(c, SDL_CONTROLLER_AXIS_TRIGGERLEFT), rt = axis(c, SDL_CONTROLLER_AXIS_TRIGGERRIGHT);
    p->buttons[6] = lt > 0 ? lt : 0;
    p->buttons[7] = rt > 0 ? rt : 0;
    p->axes[0] = axis(c, SDL_CONTROLLER_AXIS_LEFTX);
    p->axes[1] = axis(c, SDL_CONTROLLER_AXIS_LEFTY);
    p->axes[2] = axis(c, SDL_CONTROLLER_AXIS_RIGHTX);
    p->axes[3] = axis(c, SDL_CONTROLLER_AXIS_RIGHTY);
}

int mvmz_app_main(int argc, char **argv)
{
    (void)argc;
    (void)argv;
    mvmz_log_open(MVMZ_PS4_DATA "/log.txt");
    mvmz_log("launcher: ---- start ----");
    mkdir(MVMZ_PS4_DATA "/games", 0777);
    mkdir(MVMZ_PS4_DATA "/user", 0777);
    char name[256];
    if (pick_game(name, sizeof name) != 0) {
        mvmz_log("launcher: no game in " MVMZ_PS4_DATA "/games");
        mvmz_ps4_notify("mvmz: no game found in " MVMZ_PS4_DATA "/games");
        mvmz_log_open(NULL);
        return 1;
    }
    static char game_dir[512], user_dir[512], storage[600];
    snprintf(game_dir, sizeof game_dir, MVMZ_PS4_DATA "/games/%s", name);
    snprintf(user_dir, sizeof user_dir, MVMZ_PS4_DATA "/user/%s", name);
    snprintf(storage, sizeof storage, "%s/localStorage.json", user_dir);
    mkdir(user_dir, 0777);
    memset(&g_cfg, 0, sizeof g_cfg);
    g_cfg.game_dir = game_dir;
    g_cfg.user_dir = user_dir;
    g_cfg.storage_file = storage;
    g_cfg.strres = 1;
    g_cfg.stats_interval = 5;
    mvmz_log("launcher: game %s, user folder %s", game_dir, user_dir);

    SDL_Init(SDL_INIT_GAMECONTROLLER | SDL_INIT_AUDIO);
    MvmzGlConfig gl = {1920, 1080, 1};
    g_have_gl = mvmz_gl_create(&gl) == 0;
    if (g_have_gl)
        mvmz_gl_release_current();
    else
        mvmz_ps4_notify("mvmz: no GL (shader compiler modules missing? see the log)");

    SDL_AudioSpec want, have;
    memset(&want, 0, sizeof want);
    want.freq = MVMZ_AUDIO_RATE;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = 512;
    want.callback = audio_cb;
    SDL_AudioDeviceID dev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);   // SDL converts if it must
    if (dev) {
        mvmz_audio_set_device(1);
        SDL_PauseAudioDevice(dev, 0);
        mvmz_log("launcher: audio device %d Hz, %d channels, %d frames per call", have.freq, have.channels, have.samples);
    } else {
        mvmz_log("launcher: no audio device: %s", SDL_GetError());
    }

    SDL_GameController *pads[4] = {NULL, NULL, NULL, NULL};
    SDL_Thread *t = g_have_gl ? SDL_CreateThreadWithStackSize(runtime_thread, "runtime", 16 * 1024 * 1024, NULL) : NULL;
    if (!t) {
        if (g_have_gl)
            mvmz_log("launcher: cannot create the runtime thread: %s", SDL_GetError());
        g_done = 1;
    }
    while (!g_done) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT)
                g_quit = 1;
            else if (e.type == SDL_CONTROLLERDEVICEADDED) {
                for (int i = 0; i < 4; i++)
                    if (!pads[i]) {
                        pads[i] = SDL_GameControllerOpen(e.cdevice.which);
                        mvmz_log("launcher: controller %d connected: %s", i, pads[i] ? SDL_GameControllerName(pads[i]) : SDL_GetError());
                        break;
                    }
            } else if (e.type == SDL_CONTROLLERDEVICEREMOVED) {
                for (int i = 0; i < 4; i++)
                    if (pads[i] && SDL_JoystickInstanceID(SDL_GameControllerGetJoystick(pads[i])) == e.cdevice.which) {
                        SDL_GameControllerClose(pads[i]);
                        pads[i] = NULL;
                        mvmz_log("launcher: controller %d disconnected", i);
                    }
            }
        }
        MvmzPad now[4];
        memset(now, 0, sizeof now);
        for (int i = 0; i < 4; i++)
            if (pads[i])
                read_pad(pads[i], &now[i]);
        pthread_mutex_lock(&g_pad_lock);
        memcpy(g_pads, now, sizeof now);
        pthread_mutex_unlock(&g_pad_lock);
        SDL_Delay(4);
    }
    if (t)
        SDL_WaitThread(t, NULL);
    mvmz_log("launcher: runtime ended with %d", g_rc);
    if (dev) {
        SDL_CloseAudioDevice(dev);
        mvmz_audio_set_device(0);
    }
    for (int i = 0; i < 4; i++)
        if (pads[i])
            SDL_GameControllerClose(pads[i]);
    if (g_rc != 0) {
        char msg[300];
        snprintf(msg, sizeof msg, "mvmz: %s stopped with an error (see " MVMZ_PS4_DATA "/log.txt)", name);
        mvmz_ps4_notify(msg);
    }
    if (g_have_gl) {
        mvmz_gl_make_current();
        mvmz_gl_destroy();
    }
    mvmz_log_open(NULL);
    return g_rc;
}
