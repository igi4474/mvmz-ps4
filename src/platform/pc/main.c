// PC runner: one game, rendered offscreen through EGL (Mesa), for development and tests.
//   mvmz [options] <game folder>
//     --frames N         stop after N frames (exit code 2)
//     --virtual-clock    the clock advances exactly 1/60 s per frame, no pacing (tests)
//     --test FILE.js     a test script run before index.html (window.__mvmzTest); repeatable
//     --shots DIR        where __mvmzTest.shot(name) writes PNGs
//     --storage FILE     localStorage file (default: none, nothing kept)
//     --no-strres        do not resolve obfuscated plugin strings
//     --log-scripts      log each game script's compile and run time
//     --user DIR         the game's user folder (APPDATA and the rest; default <game>/mvmz-user)
//     --stats SEC        log STATS lines (frame times, counters) every SEC seconds
//     --max-updates N    at most N MV/MZ game updates per frame (the PS4 menu's "When behind")
// MVMZ_TEST_PADS=1: pad 0 is a test pad (tests/api/pads.js): button 0 held for 30 frames in every
// 60, left stick at (0.5, -0.25); pad 1 unplugged.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gl/glctx.h"
#include "host/clock.h"
#include "js/runtime.h"
#include "webgl/webgl.h"

static double pc_present(void)
{
    double t0 = mvmz_mono_ms();
    int sw, sh;
    mvmz_gl_screen_size(&sw, &sh);
    mvmz_webgl_present(sw, sh);
    mvmz_gl_present();
    return mvmz_mono_ms() - t0;
}

static void test_pads(MvmzPad pads[4])
{
    static int frame;
    pads[0].connected = 1;
    snprintf(pads[0].id, sizeof pads[0].id, "mvmz test pad");
    pads[0].buttons[0] = (frame++ % 60) < 30 ? 1.0f : 0.0f;
    pads[0].axes[0] = 0.5f;
    pads[0].axes[1] = -0.25f;
}

static int usage(const char *argv0)
{
    fprintf(stderr, "usage: %s [--frames N] [--virtual-clock] [--test FILE.js] [--shots DIR] [--storage FILE]\n"
                    "          [--user DIR] [--no-strres] [--log-scripts] [--stats SEC] [--max-updates N] <game folder>\n", argv0);
    return 64;
}

int main(int argc, char **argv)
{
    MvmzRuntimeConfig cfg = {0};
    int ntest = 0;
    cfg.strres = 1;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "--frames") && i + 1 < argc)
            cfg.max_frames = atoi(argv[++i]);
        else if (!strcmp(a, "--virtual-clock"))
            cfg.virtual_clock = 1;
        else if (!strcmp(a, "--test") && i + 1 < argc && ntest < 8)
            cfg.test_scripts[ntest++] = argv[++i];
        else if (!strcmp(a, "--shots") && i + 1 < argc)
            cfg.shot_dir = argv[++i];
        else if (!strcmp(a, "--storage") && i + 1 < argc)
            cfg.storage_file = argv[++i];
        else if (!strcmp(a, "--user") && i + 1 < argc)
            cfg.user_dir = argv[++i];
        else if (!strcmp(a, "--no-strres"))
            cfg.strres = 0;
        else if (!strcmp(a, "--log-scripts"))
            cfg.log_scripts = 1;
        else if (!strcmp(a, "--max-updates") && i + 1 < argc)
            mvmz_runtime_set_max_updates(atoi(argv[++i]));
        else if (!strcmp(a, "--stats") && i + 1 < argc)
            cfg.stats_interval = atof(argv[++i]);
        else if (a[0] == '-')
            return usage(argv[0]);
        else
            cfg.game_dir = a;
    }
    if (!cfg.game_dir)
        return usage(argv[0]);
    // absolute game path: NW.js paths (process.mainModule.filename, save folder) are absolute
    char *abs = realpath(cfg.game_dir, NULL);
    if (!abs) {
        fprintf(stderr, "%s: no such folder: %s\n", argv[0], cfg.game_dir);
        return 1;
    }
    cfg.game_dir = abs;
    MvmzGlConfig gl = {1920, 1080, 0};
    if (mvmz_gl_create(&gl) != 0)
        return 1;
    MvmzPlatform pf = {pc_present, NULL, 0, getenv("MVMZ_TEST_PADS") ? test_pads : NULL};
    int rc = mvmz_runtime_run(&cfg, &pf);
    mvmz_gl_destroy();
    free(abs);
    return rc;
}
