// Phase 1 spike app: runs every measurement in one go and logs the results.
//   1. GL probe: implementation info + upload/draw microbenchmarks
//   2. Octane under QuickJS
//   3. each game headless (boot/title/map/menu/battle), with every shader program the game links
//      compiled by the real GL
//   4. each game again, rendered through the WebGL binding (frames on screen, GPU time per frame,
//      a screenshot per phase)
//   5. after the summary line: can the process get executable memory (spike/execmem.c; a failed
//      attempt may end the process, which is why it runs last)
// PS4: paths are fixed (/app0/spike/..., /data/mvmz-ps4/games/<name>), the log also goes to
// /data/mvmz-ps4/spike-log.txt, and the screen shows the result colour at the end
// (green = all passed, red = something failed) until a button is pressed.
// PC:  spike_app <octane dir> <harness dir> <game dir>...   (screenshots: $MVMZ_SHOTS if set)
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "gl/gl.h"
#include "gl/glctx.h"
#include "host/clock.h"
#include "host/log.h"
#include "spike/execmem.h"
#include "spike/glprobe.h"
#include "spike/headless.h"
#include "spike/jsbench.h"
#include "spike/render.h"

#ifdef MVMZ_PS4
#include <SDL.h>
#include "platform/ps4/ps4.h"
#endif

static void show(float r, float g, float b)
{
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, 1920, 1080);
    glClearColor(r, g, b, 1);
    glClear(GL_COLOR_BUFFER_BIT);
    mvmz_gl_present();
}

static int game_has(const char *game, const char *rel)
{
    char p[1200];
    snprintf(p, sizeof p, "%s/%s", game, rel);
    FILE *f = fopen(p, "rb");
    if (f)
        fclose(f);
    return f != NULL;
}

// Extra rendered passes after the measured ones (their timings are not comparable): the first MV
// game with bufferSubData passed through as is (does the re-allocation fix MV's PS4 rendering?),
// and the first MZ game's boot and title with a GL error check after every call. They do not
// count as failures; they are read from the log and the screenshots (tagged in their names).
static void diagnostic_passes(int ngames, char **games, const char *harness)
{
    for (int i = 0; i < ngames; i++)
        if (game_has(games[i], "js/rpg_core.js")) {
            mvmz_log("spike: === diagnostic: %s rendered with MVMZ_BUFSUB=plain ===", games[i]);
            setenv("MVMZ_BUFSUB", "plain", 1);
            headless_set_shot_tag("bufsub-plain");
            mvmz_log("spike: diagnostic bufsub-plain %s -> %d", games[i], headless_run(games[i], harness, 0));
            unsetenv("MVMZ_BUFSUB");
            break;
        }
    // every binding call timed (logged over 4 ms) and checked for GL errors: which call waits for
    // the vsync inside the frame, and which ones raise MZ's boot errors
    for (int i = 0; i < ngames; i++)
        if (game_has(games[i], "js/rmmz_core.js")) {
            mvmz_log("spike: === diagnostic: %s rendered with MVMZ_GL_TRACE=4, 900 frames ===", games[i]);
            setenv("MVMZ_GL_TRACE", "4", 1);
            headless_set_shot_tag("gltrace");
            mvmz_log("spike: diagnostic gltrace %s -> %d", games[i], headless_run(games[i], harness, 900));
            unsetenv("MVMZ_GL_TRACE");
            break;
        }
    // MV with the trace too, and then MV without waiting for vsync at the swap
    for (int i = 0; i < ngames; i++)
        if (game_has(games[i], "js/rpg_core.js")) {
            mvmz_log("spike: === diagnostic: %s rendered with MVMZ_GL_TRACE=4, 900 frames ===", games[i]);
            setenv("MVMZ_GL_TRACE", "4", 1);
            headless_set_shot_tag("gltrace");
            mvmz_log("spike: diagnostic gltrace %s -> %d", games[i], headless_run(games[i], harness, 900));
            unsetenv("MVMZ_GL_TRACE");
            mvmz_log("spike: === diagnostic: %s rendered with swap interval 0 ===", games[i]);
            mvmz_gl_set_swap_interval(0);
            headless_set_shot_tag("novsync");
            mvmz_log("spike: diagnostic novsync %s -> %d", games[i], headless_run(games[i], harness, 0));
            mvmz_gl_set_swap_interval(1);
            break;
        }
    headless_set_shot_tag(NULL);
}

// have_gl: a context was created on this thread or handed to it
static int run_all(const char *octane, const char *harness, int ngames, char **games, int have_gl, const char *shots)
{
    int failures = 0;
    double t0 = mvmz_mono_ms();
    if (have_gl) {
        show(0.1f, 0.1f, 0.5f);   // blue: running
        glprobe_info();
        glprobe_uniform_arrays();
        glprobe_bench(1920, 1080);
        show(0.1f, 0.1f, 0.5f);
        headless_set_program_check(glprobe_check_program);
    } else {
        mvmz_log("spike: no GL, skipping the GL probe");
        failures++;
    }
    mvmz_log("spike: === Octane ===");
    if (jsbench_run(octane, 0, NULL) != 0)
        failures++;
    for (int i = 0; i < ngames; i++) {
        mvmz_log("spike: === headless %s ===", games[i]);
        if (have_gl)
            show(0.1f, 0.1f, 0.5f);
        int rc = headless_run(games[i], harness, 0);
        mvmz_log("spike: headless %s -> %d", games[i], rc);
        if (rc != 0)
            failures++;
    }
    if (have_gl)
        mvmz_log("spike: shader programs compiled by the GL: %d ok, %d failed", glprobe_programs_ok, glprobe_programs_failed);
    failures += glprobe_programs_failed;
    if (have_gl) {
        headless_set_renderer(render_renderer(shots));
        for (int i = 0; i < ngames; i++) {
            mvmz_log("spike: === rendered %s ===", games[i]);
            int rc = headless_run(games[i], harness, 0);
            mvmz_log("spike: rendered %s -> %d", games[i], rc);
            if (rc != 0)
                failures++;
        }
        diagnostic_passes(ngames, games, harness);
        headless_set_renderer(NULL);
    }
    mvmz_log("spike: done in %.1f s, %d failure(s)", (mvmz_mono_ms() - t0) / 1000.0, failures);
    execmem_probe();
    if (have_gl)
        show(failures ? 0.6f : 0.1f, failures ? 0.1f : 0.6f, 0.1f);
    return failures ? 1 : 0;
}

#ifdef MVMZ_PS4
static struct {
    int have_gl, n;
    char **games;
} g_job;

static int worker(void *arg)
{
    int have_gl = g_job.have_gl && mvmz_gl_make_current() == 0;
    mkdir(MVMZ_PS4_DATA "/shots", 0777);
    int rc = run_all("/app0/spike/octane", "/app0/spike/headless", g_job.n, g_job.games, have_gl, MVMZ_PS4_DATA "/shots");
    if (have_gl)
        mvmz_gl_release_current();
    return rc;
}

int mvmz_app_main(int argc, char **argv)
{
    mvmz_log_open(MVMZ_PS4_DATA "/spike-log.txt");
    mvmz_log("spike: ---- start ----");
    // games: every folder in /data/mvmz-ps4/games with an index.html
    static char paths[16][256];
    static char *games[16];
    int n = 0;
    DIR *d = opendir(MVMZ_PS4_DATA "/games");
    if (d) {
        struct dirent *de;
        while ((de = readdir(d)) && n < 16) {
            if (de->d_name[0] == '.')
                continue;
            snprintf(paths[n], sizeof paths[n], MVMZ_PS4_DATA "/games/%s", de->d_name);
            char idx[300];
            snprintf(idx, sizeof idx, "%s/index.html", paths[n]);
            FILE *f = fopen(idx, "rb");
            if (!f) {
                mvmz_log("spike: %s has no index.html, skipped", paths[n]);
                continue;
            }
            fclose(f);
            games[n] = paths[n];
            n++;
        }
        closedir(d);
    }
    if (!n)
        mvmz_log("spike: no games in " MVMZ_PS4_DATA "/games");
    SDL_Init(SDL_INIT_GAMECONTROLLER);
    // GL context on the main thread; the work runs on a thread with a 16 MB stack (the main thread
    // has 2 MB, and QuickJS is allowed 4 MB) that takes the context over, as mkxp-z's RGSS thread.
    MvmzGlConfig cfg = {1920, 1080, 0};
    g_job.have_gl = mvmz_gl_create(&cfg) == 0;
    if (g_job.have_gl)
        mvmz_gl_release_current();
    g_job.n = n;
    g_job.games = games;
    SDL_Thread *t = SDL_CreateThreadWithStackSize(worker, "spike", 16 * 1024 * 1024, NULL);
    int rc = 1;
    if (t)
        SDL_WaitThread(t, &rc);
    else
        mvmz_log("spike: cannot create the worker thread: %s", SDL_GetError());
    if (g_job.have_gl)
        mvmz_gl_make_current();
    mvmz_ps4_notify(rc ? "mvmz spike: finished with failures (see log)" : "mvmz spike: all tests passed");
    // keep the result colour up until a button press (or 10 minutes)
    for (int i = 0; i < SDL_NumJoysticks(); i++)
        if (SDL_IsGameController(i))
            SDL_GameControllerOpen(i);
    double end = mvmz_mono_ms() + 600000;
    while (mvmz_mono_ms() < end) {
        SDL_Event e;
        int pressed = 0;
        while (SDL_PollEvent(&e))
            if (e.type == SDL_CONTROLLERBUTTONDOWN)
                pressed = 1;
        if (pressed)
            break;
        SDL_Delay(50);
    }
    mvmz_gl_destroy();
    mvmz_log_open(NULL);
    return rc;
}
#else
int main(int argc, char **argv)
{
    if (argc < 3) {
        fprintf(stderr, "usage: %s <octane dir> <harness dir> <game dir>...\n", argv[0]);
        return 2;
    }
    MvmzGlConfig cfg = {1920, 1080, 0};
    int have_gl = mvmz_gl_create(&cfg) == 0;
    int rc = run_all(argv[1], argv[2], argc - 3, argv + 3, have_gl, getenv("MVMZ_SHOTS"));
    mvmz_gl_destroy();
    return rc;
}
#endif
