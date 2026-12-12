// JSC trial, milestone 1 (docs/JSC-STUDY.md §11): the console app. Runs tools/bench/mz-bench.js
// headless (null WebGL, no-op Canvas: JS only) on one game, on JavaScriptCore with its JIT
// (spike/jsc/jsc_headless.c), then on QuickJS (spike/headless.c), twice each, and logs the BENCH
// lines of every run. Both engines load the same harness files and run identical JS.
//
// PS4: the game is /data/mvmz-ps4/games/<name> from /data/mvmz-ps4/jsc-trial.txt (first line),
// else mz-visu; KEY=VALUE lines after it are set as environment variables first (JSC options:
// JSC_<name>). The bench and harness come from the package (/app0/jsc/...). The log goes to klog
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
extern int jsc_headless_frame_marks;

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
    // QuickJS first in each round, so the peak RSS logged after its first run is its own (getrusage
    // keeps the process high-water mark); MVMZ_TRIAL_QJS=0 skips QuickJS
    const char *qe = getenv("MVMZ_TRIAL_QJS");
    int with_qjs = !(qe && !strcmp(qe, "0"));
    for (int round = 1; round <= 2; round++) {
        double t0;
        if (with_qjs) {
            t0 = mvmz_mono_ms();
            mvmz_log("jsc-trial: ---- QuickJS run %d ----", round);
            int q = headless_run(game, harness, 20000);
            mvmz_log("jsc-trial: QuickJS run %d exit %d in %.1f s, peak RSS %ld KB", round, q,
                     (mvmz_mono_ms() - t0) / 1000, peak_rss_kb());
            rc |= q;
        }
        t0 = mvmz_mono_ms();
        mvmz_log("jsc-trial: ---- JSC run %d ----", round);
        if (jsc_headless_frame_marks)
            fprintf(stderr, "== JSC run %d\n", round);
        int j = jsc_headless_run(game, harness, 20000);
        mvmz_log("jsc-trial: JSC run %d exit %d in %.1f s, peak RSS %ld KB", round, j, (mvmz_mono_ms() - t0) / 1000,
                 peak_rss_kb());
        rc |= j;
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
    // the JIT reserves 1 GB for code on x86_64 by default; 64 MB is plenty for one game
    setenv("JSC_jitMemoryReservationSize", "67108864", 1);
    // jsc-trial.txt: the game folder on the first line; then KEY=VALUE lines set before JSC starts
    // (JSC reads JSC_<option> variables), so options can be tried without a rebuild
    FILE *f = fopen(MVMZ_PS4_DATA "/jsc-trial.txt", "rb");
    if (f) {
        char line[256];
        for (int n = 0; fgets(line, sizeof line, f); n++) {
            line[strcspn(line, "\r\n")] = 0;
            char *eq = strchr(line, '=');
            if (n == 0 && !eq && line[0])
                snprintf(name, sizeof name, "%s", line);
            else if (eq) {
                *eq = 0;
                setenv(line, eq + 1, 1);
                mvmz_log("jsc-trial: %s=%s", line, eq + 1);
            }
        }
        fclose(f);
    }
    snprintf(g_game, sizeof g_game, MVMZ_PS4_DATA "/games/%s", name);
    // JSC's dataLog writes to stderr: keep it in a file, with a marker per frame (jsc_headless.c), so
    // reports asked for in jsc-trial.txt (JSC_reportCompileTimes=1, JSC_logGC=1) match frames
    if (freopen(MVMZ_PS4_DATA "/jsc-datalog.txt", "w", stderr)) {
        static char buf[1 << 16];
        setvbuf(stderr, buf, _IOFBF, sizeof buf);
        jsc_headless_frame_marks = 1;
    }
    SDL_Init(0);
    // a 16 MB stack, as the spike app: the main thread has 2 MB
    SDL_Thread *t = SDL_CreateThreadWithStackSize(worker, "jsc-trial", 16 * 1024 * 1024, NULL);
    int rc = 1;
    if (t)
        SDL_WaitThread(t, &rc);
    else
        mvmz_log("jsc-trial: cannot create the worker thread: %s", SDL_GetError());
    fflush(stderr);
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
    jsc_headless_frame_marks = getenv("MVMZ_TRIAL_MARKS") != NULL;   // as on the PS4, into stderr
    return run_all(argv[1], argv[2], argv[3]);
}
#endif
