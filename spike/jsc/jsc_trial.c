// JSC trial, milestone 1 (docs/JSC-STUDY.md §11): the console app. Runs tools/bench/mz-bench.js
// headless (null WebGL, no-op Canvas: JS only) on one game, first on QuickJS (spike/headless.c),
// then on JavaScriptCore with its JIT (spike/jsc/jsc_headless.c), each twice, and logs the BENCH
// lines of every run. Both engines load the same harness files and run identical JS.
//
// PS4: the game is /data/mvmz-ps4/games/<name> from /data/mvmz-ps4/jsc-trial.txt (first line),
// else mz-visu; the bench and harness come from the package (/app0/jsc/...). The log goes to klog
// and /data/mvmz-ps4/jsc-trial-log.txt. A notification says when it is done.
// PC:  jsc_trial <game dir> <harness dir> <mz-bench.js>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>

#include "host/clock.h"
#include "host/log.h"
#include "spike/headless.h"
#ifdef MVMZ_PS4
#include <SDL.h>
#include "platform/ps4/ps4.h"
#endif

int jsc_headless_run(const char *game_dir, const char *harness_dir, int max_frames);

static long peak_rss_kb(void)
{
    struct rusage ru;
    return getrusage(RUSAGE_SELF, &ru) == 0 ? ru.ru_maxrss : -1;
}

static int run_all(const char *game, const char *harness, const char *bench)
{
    setenv("MVMZ_HEADLESS_BENCH", bench, 1);
    mvmz_log("jsc-trial: game %s, bench %s", game, bench);
    int rc = 0;
    for (int round = 1; round <= 2; round++) {
        double t0 = mvmz_mono_ms();
        mvmz_log("jsc-trial: ---- QuickJS run %d ----", round);
        int q = headless_run(game, harness, 20000);
        mvmz_log("jsc-trial: QuickJS run %d exit %d in %.1f s, peak RSS %ld KB", round, q, (mvmz_mono_ms() - t0) / 1000,
                 peak_rss_kb());
        t0 = mvmz_mono_ms();
        mvmz_log("jsc-trial: ---- JSC run %d ----", round);
        int j = jsc_headless_run(game, harness, 20000);
        mvmz_log("jsc-trial: JSC run %d exit %d in %.1f s, peak RSS %ld KB", round, j, (mvmz_mono_ms() - t0) / 1000,
                 peak_rss_kb());
        rc |= q | j;
    }
    mvmz_log("jsc-trial: done, %s", rc ? "with failures" : "all runs finished");
    return rc;
}

#ifdef MVMZ_PS4
static char g_game[512];

static int worker(void *arg)
{
    (void)arg;
    return run_all(g_game, "/app0/jsc/headless", "/app0/jsc/mz-bench.js");
}

int mvmz_app_main(int argc, char **argv)
{
    mvmz_log_open(MVMZ_PS4_DATA "/jsc-trial-log.txt");
    mvmz_log("jsc-trial: ---- start ----");
    char name[128] = "mz-visu";
    FILE *f = fopen(MVMZ_PS4_DATA "/jsc-trial.txt", "rb");
    if (f) {
        if (fgets(name, sizeof name, f))
            name[strcspn(name, "\r\n")] = 0;
        fclose(f);
    }
    snprintf(g_game, sizeof g_game, MVMZ_PS4_DATA "/games/%s", name);
    SDL_Init(0);
    // a 16 MB stack, as the spike app: the main thread has 2 MB
    SDL_Thread *t = SDL_CreateThreadWithStackSize(worker, "jsc-trial", 16 * 1024 * 1024, NULL);
    int rc = 1;
    if (t)
        SDL_WaitThread(t, &rc);
    else
        mvmz_log("jsc-trial: cannot create the worker thread: %s", SDL_GetError());
    mvmz_ps4_notify(rc ? "mvmz JSC trial: finished with failures (see log)" : "mvmz JSC trial: done");
    mvmz_log_open(NULL);
    return rc;
}
#else
int main(int argc, char **argv)
{
    if (argc < 4) {
        fprintf(stderr, "usage: %s <game dir> <harness dir> <mz-bench.js>\n", argv[0]);
        return 2;
    }
    return run_all(argv[1], argv[2], argv[3]);
}
#endif
