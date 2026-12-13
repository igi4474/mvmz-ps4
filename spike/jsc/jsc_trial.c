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

// mvmz_js_jsc.cpp: the RAM size JSC's heap sizing uses (JSC_forceRAMSize, else the system's)
double mjs_jsc_ram_mb(void);
unsigned long long mjs_jsc_system_ram(void);
#include "spike/headless.h"
#ifdef MVMZ_PS4
#include <SDL.h>
#include "platform/ps4/ps4.h"
#endif

int jsc_headless_run(const char *game_dir, const char *harness_dir, int max_frames);
// render mode (MVMZ_TRIAL_RENDER=1): the WebGL binding on both engines (spike/render.c twice)
#include "gl/glctx.h"
#include "spike/render.h"
typedef struct JscRenderer JscRenderer;
void jsc_headless_set_renderer(const JscRenderer *r);
const JscRenderer *render_jsc_renderer(const char *shot_dir);
extern int jsc_headless_frame_marks;
// jsc_datalog.cpp: JSC's dataLog into memory, saved between runs
int jsc_datalog_to_memory(size_t cap);
void jsc_datalog_mark(const char *line);
long jsc_datalog_save(const char *path);
int jsc_guard_selftest(int threads);
static const char *g_datalog_path;
#ifdef MVMZ_PS4
// jsc_cpus.c: CPU masks of the game thread and of the threads JSC starts
void jsc_cpus_setup(void);
void jsc_cpus_log(const char *what);
void jsc_cpus_malloc_bench(void);
#endif

static long peak_rss_kb(void)
{
    struct rusage ru;
    return getrusage(RUSAGE_SELF, &ru) == 0 ? ru.ru_maxrss : -1;
}

void callbench_run(void);   // callbench.c: one native call, QuickJS against JSC

static int run_all(const char *game, const char *harness, const char *bench)
{
    callbench_run();
    setenv("MVMZ_HEADLESS_BENCH", bench, 1);
    mvmz_log("jsc-trial: game %s, bench %s", game, bench);
    const char *re = getenv("MVMZ_TRIAL_RENDER");
    if (re && atoi(re) > 0) {   // the GL context is current on this thread (made by the caller)
        const char *shots = getenv("MVMZ_TRIAL_SHOTS");
        headless_set_renderer(render_renderer(shots));
        jsc_headless_set_renderer(render_jsc_renderer(shots));
        int si = mvmz_gl_set_swap_interval(0);   // present must not wait for the flip
        mvmz_log("jsc-trial: rendering with the WebGL binding on both engines (GL %s, swap interval 0: %s)",
                 mvmz_gl_backend(), si == 0 ? "set" : "not available");
    }
    int rc = 0;
    // QuickJS first in each round, so the peak RSS logged after its first run is its own (getrusage
    // keeps the process high-water mark); MVMZ_TRIAL_QJS=0 skips QuickJS
    const char *qe = getenv("MVMZ_TRIAL_QJS");
    int with_qjs = !(qe && !strcmp(qe, "0"));
    // MVMZ_TRIAL_ROUNDS: runs per engine (default 2)
    int rounds = getenv("MVMZ_TRIAL_ROUNDS") ? atoi(getenv("MVMZ_TRIAL_ROUNDS")) : 2;
    for (int round = 1; round <= rounds; round++) {
        double t0;
        if (with_qjs) {
            t0 = mvmz_mono_ms();
            mvmz_log("jsc-trial: ---- QuickJS run %d ----", round);
            int q = headless_run(game, harness, 20000);
            mvmz_log("jsc-trial: QuickJS run %d exit %d in %.1f s, peak RSS %ld KB", round, q,
                     (mvmz_mono_ms() - t0) / 1000, peak_rss_kb());
#ifdef MVMZ_PS4
            mvmz_ps4_mem_line("jsc-trial: mem after the QuickJS run: ");
            mvmz_ps4_mi_report("after the QuickJS run");
#endif
            rc |= q;
        }
        t0 = mvmz_mono_ms();
        mvmz_log("jsc-trial: ---- JSC run %d ----", round);
        if (jsc_headless_frame_marks) {
            char mark[32];
            snprintf(mark, sizeof mark, "== JSC run %d\n", round);
            jsc_datalog_mark(mark);
        }
        int j = jsc_headless_run(game, harness, 20000);
        if (jsc_headless_frame_marks)
            mvmz_log("jsc-trial: JSC log %ld bytes to %s", jsc_datalog_save(g_datalog_path), g_datalog_path);
        mvmz_log("jsc-trial: JSC run %d exit %d in %.1f s, peak RSS %ld KB", round, j, (mvmz_mono_ms() - t0) / 1000,
                 peak_rss_kb());
        mvmz_log("jsc-trial: JSC sized its heap for %.0f MB of RAM (system %.0f MB)", mjs_jsc_ram_mb(),
                 (double)mjs_jsc_system_ram() / 1048576.0);
#ifdef MVMZ_PS4
        jsc_cpus_log("game thread after the JSC run");
        mvmz_ps4_mem_report_peak("after the JSC run");   // with the JIT pool's mapping (memstat.c)
        mvmz_ps4_mi_report("after the JSC run");
#endif
        rc |= j;
    }
    mvmz_log("jsc-trial: done, %s", rc ? "with failures" : "all runs finished");
#ifdef MVMZ_PS4
    // does the JIT pool count in the mapping budget (docs/JSC-STUDY.md §13.5)? map until refused
    if (getenv("MVMZ_TRIAL_MEM_LIMIT"))
        mvmz_ps4_mem_limit();
#endif
    return rc;
}

#ifdef MVMZ_PS4
static char g_game[512];

static int g_have_gl;

static int worker(void *arg)
{
    (void)arg;
    if (g_have_gl && mvmz_gl_make_current() != 0) {
        mvmz_log("jsc-trial: cannot take the GL context over");
        return 1;
    }
    // before any JSC thread: threads racing on one function-local static must not abort
    mvmz_log("jsc-trial: static-init guard test, 6 threads: %d construction(s)", jsc_guard_selftest(6));
    jsc_cpus_malloc_bench();
    jsc_cpus_setup();
    return run_all(g_game, "/app0/jsc/headless", "/app0/jsc/mz-bench.js");
}

int mvmz_app_main(int argc, char **argv)
{
    mvmz_log_open(MVMZ_PS4_DATA "/jsc-trial-log.txt");
    mvmz_log("jsc-trial: ---- start ----");
    mvmz_ps4_mem_budget("jsc-trial start");
    mvmz_ps4_alloc_check("/app0/eboot.bin");
    char name[128] = "mz-visu";
    // JSC's executable pool: 1 GB on x86_64 by default, one plain mmap that counts in the process's
    // mapping budget (~1.68 GB, docs/JSC-STUDY.md §13.5); set explicitly (jsc-trial.txt may override)
    setenv("JSC_jitMemoryReservationSize", "100663296", 1);   // 96 MB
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
#ifdef MVMZ_PS4
                if (!strncmp(line, "mi_", 3)) {   // mi_purge_delay=0: a mimalloc option
                    mvmz_ps4_mi_option(line + 3, eq + 1);
                    continue;
                }
#endif
                setenv(line, eq + 1, 1);
                mvmz_log("jsc-trial: %s=%s", line, eq + 1);
            }
        }
        fclose(f);
    }
    mvmz_log("jsc-trial: JIT executable pool %.0f MB (JSC_jitMemoryReservationSize)",
             atof(getenv("JSC_jitMemoryReservationSize")) / 1048576.0);
    snprintf(g_game, sizeof g_game, MVMZ_PS4_DATA "/games/%s", name);
    // JSC's dataLog into memory, with a marker per frame (jsc_headless.c), saved after each JSC run,
    // so reports asked for in jsc-trial.txt (JSC_reportCompileTimes=1, JSC_logGC=1) match frames.
    // (Into a file directly it stalled the game thread: WTF writes its log unbuffered.)
    g_datalog_path = MVMZ_PS4_DATA "/jsc-datalog.txt";
    remove(g_datalog_path);
    jsc_headless_frame_marks = jsc_datalog_to_memory(32u << 20);
    jsc_cpus_log("main thread");
    SDL_Init(0);
    const char *re = getenv("MVMZ_TRIAL_RENDER");
    if (re && atoi(re) > 0) {   // GL on the main thread, handed to the worker (as the spike app)
        MvmzGlConfig cfg = {1920, 1080, 0};
        g_have_gl = mvmz_gl_create(&cfg) == 0;
        if (g_have_gl)
            mvmz_gl_release_current();
        else
            unsetenv("MVMZ_TRIAL_RENDER");
    }
    // a 16 MB stack, as the spike app: the main thread has 2 MB
    SDL_Thread *t = SDL_CreateThreadWithStackSize(worker, "jsc-trial", 16 * 1024 * 1024, NULL);
    int rc = 1;
    if (t)
        SDL_WaitThread(t, &rc);
    else
        mvmz_log("jsc-trial: cannot create the worker thread: %s", SDL_GetError());
    // a queue of settings: if jsc-trial-next.txt exists, it becomes jsc-trial.txt for the next
    // launch (this run's settings and JSC log are kept as jsc-trial-prev.txt, jsc-datalog-prev.txt),
    // and jsc-trial-next2.txt ... next9.txt move up one place
    FILE *nx = fopen(MVMZ_PS4_DATA "/jsc-trial-next.txt", "rb");
    const char *tag = getenv("MVMZ_TRIAL_TAG");
    if (nx) {
        fclose(nx);
        rename(MVMZ_PS4_DATA "/jsc-trial.txt", MVMZ_PS4_DATA "/jsc-trial-prev.txt");
        if (!tag)
            rename(MVMZ_PS4_DATA "/jsc-datalog.txt", MVMZ_PS4_DATA "/jsc-datalog-prev.txt");
        rename(MVMZ_PS4_DATA "/jsc-trial-next.txt", MVMZ_PS4_DATA "/jsc-trial.txt");
        for (int i = 2; i <= 9; i++) {
            char from[128], to[128];
            snprintf(from, sizeof from, MVMZ_PS4_DATA "/jsc-trial-next%d.txt", i);
            if (i == 2)
                snprintf(to, sizeof to, MVMZ_PS4_DATA "/jsc-trial-next.txt");
            else
                snprintf(to, sizeof to, MVMZ_PS4_DATA "/jsc-trial-next%d.txt", i - 1);
            rename(from, to);
        }
        mvmz_log("jsc-trial: jsc-trial-next.txt is the next launch's jsc-trial.txt");
    }
    if (g_have_gl) {
        mvmz_gl_make_current();
        mvmz_gl_destroy();
    }
    mvmz_ps4_notify(rc ? "mvmz JSC trial: finished with failures (see log)" : "mvmz JSC trial: done");
    mvmz_log_open(NULL);
    // MVMZ_TRIAL_TAG=<tag>: this launch's logs are kept as jsc-trial-log-<tag>.txt, jsc-datalog-<tag>.txt
    if (tag && tag[0]) {
        char to[160];
        snprintf(to, sizeof to, MVMZ_PS4_DATA "/jsc-trial-log-%s.txt", tag);
        rename(MVMZ_PS4_DATA "/jsc-trial-log.txt", to);
        snprintf(to, sizeof to, MVMZ_PS4_DATA "/jsc-datalog-%s.txt", tag);
        rename(MVMZ_PS4_DATA "/jsc-datalog.txt", to);
    }
    return rc;
}
#else
int main(int argc, char **argv)
{
    if (argc < 4) {
        fprintf(stderr, "usage: %s <game dir> <harness dir> <mz-bench.js>\n", argv[0]);
        return 2;
    }
    g_datalog_path = getenv("MVMZ_TRIAL_DATALOG");   // as on the PS4: JSC's log into memory, then this file
    if (g_datalog_path) {
        remove(g_datalog_path);
        jsc_headless_frame_marks = jsc_datalog_to_memory(32u << 20);
    }
    const char *re = getenv("MVMZ_TRIAL_RENDER");
    int gl = re && atoi(re) > 0;
    MvmzGlConfig cfg = {1920, 1080, 0};
    if (gl && mvmz_gl_create(&cfg) != 0)
        return 1;
    int rc = run_all(argv[1], argv[2], argv[3]);
    if (gl)
        mvmz_gl_destroy();
    return rc;
}
#endif
