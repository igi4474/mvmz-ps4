// PC harness for the launcher UI (src/ui): runs the picker, the in-game menu and the error screen
// offscreen at 1920x1080 with scripted buttons and a virtual clock (1/60 s per frame), and writes
// PNG screenshots. Also a test: it fails if a screen does not react to its script as expected.
//   ui_shots <fonts dir> <games dir> <settings dir> <out dir> [frame.png for the menu]
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gl/gl.h"
#include "gl/glctx.h"
#include "host/fileio.h"
#include "host/log.h"
#include "media/image.h"
#include "ui/music.h"
#include "ui/ui.h"

typedef struct {
    int frame;
    unsigned held;
    const char *const *script;   // "wait N", "press X", "hold X N", "shot NAME", "end"
    int pc, wait, hold_left;
    const char *out_dir;
    GLuint fbo, tex;
    int ended;
} Harness;

static unsigned button_bit(const char *n)
{
    static const struct {
        const char *n;
        unsigned b;
    } k[] = {{"up", UI_B_UP},         {"down", UI_B_DOWN},     {"left", UI_B_LEFT},       {"right", UI_B_RIGHT},
             {"cross", UI_B_CROSS},   {"circle", UI_B_CIRCLE}, {"square", UI_B_SQUARE},   {"triangle", UI_B_TRIANGLE},
             {"options", UI_B_OPTIONS}, {"touchpad", UI_B_TOUCHPAD}, {"l1", UI_B_L1}, {"r1", UI_B_R1}};
    for (size_t i = 0; i < sizeof k / sizeof k[0]; i++)
        if (!strcmp(n, k[i].n))
            return k[i].b;
    fprintf(stderr, "ui_shots: unknown button %s\n", n);
    exit(1);
}

static void shot(Harness *h, const char *name)
{
    uint8_t *px = malloc(1920 * 1080 * 4);
    glBindFramebuffer(GL_FRAMEBUFFER, h->fbo);
    glReadPixels(0, 0, 1920, 1080, GL_RGBA, GL_UNSIGNED_BYTE, px);
    // GL rows are bottom-up
    uint8_t *row = malloc(1920 * 4);
    for (int y = 0; y < 540; y++) {
        memcpy(row, px + (size_t)y * 1920 * 4, 1920 * 4);
        memcpy(px + (size_t)y * 1920 * 4, px + (size_t)(1079 - y) * 1920 * 4, 1920 * 4);
        memcpy(px + (size_t)(1079 - y) * 1920 * 4, row, 1920 * 4);
    }
    for (size_t i = 0; i < 1920 * 1080; i++)
        px[i * 4 + 3] = 255;
    char path[600];
    snprintf(path, sizeof path, "%s/%s.png", h->out_dir, name);
    if (mvmz_image_write_png(path, px, 1920, 1080) != 0) {
        printf("FAIL cannot write %s\n", path);
    }
    free(row);
    free(px);
    printf("shot %s (frame %d)\n", name, h->frame);
}

// runs script steps until one needs a frame to pass
static void step_script(Harness *h)
{
    if (h->hold_left > 0) {
        if (--h->hold_left == 0)
            h->held = 0;
        return;
    }
    if (h->wait > 0) {
        h->wait--;
        return;
    }
    while (h->script[h->pc]) {
        char cmd[32] = "", arg[64] = "";
        int n = 0;
        sscanf(h->script[h->pc++], "%31s %63s %d", cmd, arg, &n);
        if (!strcmp(cmd, "wait")) {
            h->wait = atoi(arg) - 1;
            return;
        } else if (!strcmp(cmd, "press")) {
            h->held = button_bit(arg);
            h->hold_left = 2;
            return;
        } else if (!strcmp(cmd, "hold")) {
            h->held = button_bit(arg);
            h->hold_left = n;
            return;
        } else if (!strcmp(cmd, "shot")) {
            shot(h, arg);
        } else if (!strcmp(cmd, "end")) {
            h->ended = 1;
            return;
        }
    }
    h->ended = 1;
}

static unsigned io_buttons(void *ud)
{
    return ((Harness *)ud)->held;
}

static void io_begin(void *ud, int *w, int *h)
{
    glBindFramebuffer(GL_FRAMEBUFFER, ((Harness *)ud)->fbo);
    *w = 1920;
    *h = 1080;
}

static int io_present(void *ud)
{
    Harness *h = ud;
    glFinish();
    h->frame++;
    step_script(h);
    return h->ended;
}

static double io_now(void *ud)
{
    return ((Harness *)ud)->frame / 60.0;
}

static void reset(Harness *h, const char *const *script)
{
    h->frame = 0;
    h->held = 0;
    h->script = script;
    h->pc = h->wait = h->hold_left = h->ended = 0;
}

static int g_jit_retries;
static int retry_jit(void *ud)
{
    (void)ud;
    g_jit_retries++;
    return 0;
}

static void apply_nothing(void *ud)
{
    (*(int *)ud)++;
}

int main(int argc, char **argv)
{
    if (argc < 5) {
        fprintf(stderr, "usage: ui_shots <fonts dir> <games dir> <settings dir> <out dir> [frame.png]\n");
        return 2;
    }
    setvbuf(stdout, NULL, _IONBF, 0);
    MvmzGlConfig cfg = {1920, 1080, 0};
    if (mvmz_gl_create(&cfg) != 0)
        return 1;
    if (ui_fonts_load(argv[1]) != 0 || ui_init() != 0) {
        printf("FAIL ui init\n");
        return 1;
    }
    ui_settings_root(argv[3]);
    mvmz_mkdir_p(argv[4]);
    Harness h;
    memset(&h, 0, sizeof h);
    h.out_dir = argv[4];
    glGenTextures(1, &h.tex);
    glBindTexture(GL_TEXTURE_2D, h.tex);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1920, 1080, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    glGenFramebuffers(1, &h.fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, h.fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, h.tex, 0);
    UiIO io = {io_buttons, io_begin, io_present, io_now, &h};
    int fails = 0;

    // 1. picker: intro, browse, settings rows, quit dialog, start a game
    static const char *const picker[] = {
        "wait 8", "shot picker-intro", "wait 60", "shot picker", "press right", "wait 30", "shot picker-next",
        "press down", "wait 20", "shot picker-fps-row", "press left", "wait 20", "shot picker-fps-30", "press down", "wait 20",
        "press right", "wait 20", "shot picker-confirm", "press up", "press up", "wait 20", "press circle", "wait 20",
        "shot picker-quit-dialog", "press circle", "wait 20", "press cross", "wait 30", "shot picker-launch", "wait 60", "end"};
    reset(&h, picker);
    ui_music_init(1);
    char chosen[256] = "";
    int r = ui_picker_run(&io, argv[2], chosen, sizeof chosen);
    printf("picker: result %d, chosen \"%s\"\n", r, chosen);
    if (r != 0 || !chosen[0]) {
        printf("FAIL picker did not start a game\n");
        fails++;
    }
    {   // a game folder whose name holds a backslash (a separator to the path rules) is not a game
        char t[256];
        int eng = 0;
        if (ui_game_info(argv[2], "fixture", t, sizeof t, &eng) != 0 || ui_game_info(argv[2], "bad\\name", t, sizeof t, &eng) == 0) {
            printf("FAIL a folder name with a backslash is offered as a game\n");
            fails++;
        }
    }
    UiGame gs;
    ui_game_load(chosen, &gs);
    if (gs.fps_limit != 30 || !gs.confirm_circle) {
        printf("FAIL per-game settings not saved: fps %d confirm_circle %d\n", gs.fps_limit, gs.confirm_circle);
        fails++;
    }
    if (ui_history_get(chosen) <= 0) {
        printf("FAIL history not written\n");
        fails++;
    }

    // 1b. boot splash: fade-in, hold, skipped by a button that must not act in the picker,
    // then the picker; text only unless UI_SHOTS_LOGO names a PNG
    static const char *const splash[] = {"wait 40", "shot splash-in", "wait 25", "shot splash-hold", "press cross",
                                         "wait 12", "shot splash-skip", "wait 60", "shot picker-after-splash",
                                         "press circle", "wait 20", "press cross", "wait 2", "end"};
    reset(&h, splash);
    ui_picker_splash(1);
    // UI_SHOTS_LOGO: a PNG to check the logo layout by eye; by default a path that does not exist
    ui_picker_logo(getenv("UI_SHOTS_LOGO") ? getenv("UI_SHOTS_LOGO") : "/nonexistent/logo.png");
    chosen[0] = 0;
    r = ui_picker_run(&io, argv[2], chosen, sizeof chosen);
    if (r != 1 || chosen[0]) {
        printf("FAIL splash: the skipping button acted in the picker (result %d, chosen \"%s\")\n", r, chosen);
        fails++;
    }
    ui_picker_logo(NULL);

    // 2. empty picker
    static const char *const empty[] = {"wait 70", "shot picker-empty", "press circle", "wait 20", "press cross", "wait 2", "end"};
    reset(&h, empty);
    char nothing[600];
    snprintf(nothing, sizeof nothing, "%s/no-games-here", argv[3]);
    r = ui_picker_run(&io, nothing, chosen, sizeof chosen);
    if (r != 1) {
        printf("FAIL empty picker: quit dialog did not quit (%d)\n", r);
        fails++;
    }

    // 3. in-game menu over a game frame (the JIT check failed: Cross on its row retries, once)
    UiImage frame = {0, 0, 0};
    if (argc > 5)
        frame = ui_image_file(argv[5]);
    UiGlobal gl;
    ui_global_load(&gl);
    UiGame game;
    ui_game_load("demo", &game);
    int applied = 0;
    UiMenu m = {"A Very Long Game Title That Needs Shortening In The Menu", 'Z', frame.tex, frame.w, frame.h, 0, &gl, &game,
                "demo", apply_nothing, &applied, 1, "JavaScriptCore", UI_JIT_FAILED, retry_jit};
    static const char *const menu[] = {"wait 6", "shot menu-opening", "wait 30", "shot menu", "press down", "press left",
                                       "wait 20", "shot menu-fps", "press down", "press right", "wait 20", "shot menu-behind",
                                       "press down", "press left", "press left", "wait 20",
                                       "press down", "press right", "wait 20", "shot menu-screen", "press down", "press down",
                                       "press down", "press right", "wait 20", "shot menu-engine", "press down", "wait 20",
                                       "shot menu-jit-failed", "press cross", "wait 20", "shot menu-jit-retry",
                                       "press cross", "press down", "wait 20", "press cross", "wait 20", "shot menu-quit-confirm", "press circle",
                                       "wait 10", "press circle", "wait 30", "end"};
    reset(&h, menu);
    r = ui_menu_run(&io, &m);
    printf("menu: result %d, fps %d slow down %d volume %d screen %d, %d changes applied\n", r, game.fps_limit,
           game.slow_down, gl.volume, gl.screen, applied);
    if (r != UI_MENU_RESUME || game.fps_limit != 30 || !game.slow_down || gl.volume != 80 || gl.screen != 1 ||
        game.engine != UI_ENGINE_QUICKJS || applied != 6 || g_jit_retries != 1 || m.jit_state != UI_JIT_RETRY) {
        printf("FAIL menu did not do what the script asked\n");
        fails++;
    }
    UiGlobal gl2;
    ui_global_load(&gl2);
    UiGame game2;
    ui_game_load("demo", &game2);
    if (gl2.volume != 80 || !game2.slow_down || game2.fps_limit != 30 || game2.engine != UI_ENGINE_QUICKJS) {
        printf("FAIL menu settings not saved\n");
        fails++;
    }
    // the string resolver: on by default, "off" kept across a save (no menu row)
    if (game2.strres != 1) {
        printf("FAIL string resolver not on by default\n");
        fails++;
    }
    game2.strres = 0;
    ui_game_save("demo", &game2);
    UiGame game3;
    ui_game_load("demo", &game3);
    if (game3.strres != 0 || game3.fps_limit != 30) {
        printf("FAIL string resolver setting not saved\n");
        fails++;
    }

    // 4. FPS counter over the frame, error screen
    glBindFramebuffer(GL_FRAMEBUFFER, h.fbo);
    ui_begin(1920, 1080);
    ui_clear(ui_rgba(0, 0, 0, 1));
    if (frame.tex)
        ui_texture(frame.tex, 0, 0, 1920, 1080, 1, 1, 1);
    ui_fps_counter(UI_FPS_TL, 59.9, 16.7);
    ui_fps_counter(UI_FPS_BR, 41.2, 24.3);
    ui_end();
    shot(&h, "fps-counter");
    static const char *const err[] = {"wait 40", "shot error", "press cross", "wait 2", "end"};
    reset(&h, err);
    ui_error_screen(&io, "TypeError: Cannot read properties of undefined (reading 'width')",
                    "at Bitmap.prototype.blt (js/rpg_core.js:1204)\nat Window_Base.drawFace (js/rpg_windows.js:288)\n"
                    "at Scene_Menu.start (js/rpg_scenes.js:1650)\nThis is a long line that wraps because it does not fit into "
                    "the card at all, to show that the error screen keeps long messages readable.");
    printf(fails ? "RESULT: %d failed\n" : "RESULT: all passed\n", fails);
    return fails ? 1 : 0;
}
