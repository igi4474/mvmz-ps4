// In-game menu (touchpad), FPS counter and error screen (see ui.h).
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host/log.h"
#include "ui/ui.h"

enum { M_RESUME, M_FPS, M_BEHIND, M_VOLUME, M_SCREEN, M_COUNTER, M_CONFIRM, M_ENGINE, M_JIT, M_LIST, M_QUIT, M_N };

static const char *k_screen[UI_SCREEN_N] = {"Fit (smooth)", "Fit (sharp)", "Integer scale", "Stretch"};
static const char *k_corner[UI_FPS_N] = {"Off", "Top left", "Top right", "Bottom left", "Bottom right"};
static const char *k_engine[UI_ENGINE_N] = {"Auto", "QuickJS", "JavaScriptCore"};
static const char *k_labels[M_N] = {"Resume", "FPS limit", "When behind", "Volume", "Screen", "FPS counter", "Confirm button",
                                    "JS engine", "JIT check", "Quit to game list", "Quit mvmz-ps4"};

#define PANEL_W 700.0f
#define ROW_H 57.0f
#define ROW_Y0 280.0f

static void value_of(const UiMenu *m, int item, char *out, int sz)
{
    switch (item) {
    case M_FPS: snprintf(out, (size_t)sz, "%d", m->game->fps_limit); break;
    case M_VOLUME: snprintf(out, (size_t)sz, "%d%%", m->global->volume); break;
    case M_SCREEN: snprintf(out, (size_t)sz, "%s", k_screen[m->global->screen]); break;
    case M_COUNTER: snprintf(out, (size_t)sz, "%s", k_corner[m->global->fps_corner]); break;
    case M_CONFIRM: snprintf(out, (size_t)sz, "%s", m->game->confirm_circle ? "Circle" : "Cross"); break;
    case M_BEHIND: snprintf(out, (size_t)sz, "%s", m->game->slow_down ? "Slow down" : "Catch up"); break;
    case M_ENGINE:
        snprintf(out, (size_t)sz, "%s", m->engines ? k_engine[m->game->engine] : (m->engine_now ? m->engine_now : "QuickJS"));
        break;
    case M_JIT: {
        static const char *k_jit[] = {"Not used", "Passed", "Failed", "At next start"};
        snprintf(out, (size_t)sz, "%s", k_jit[m->jit_state >= 0 && m->jit_state <= UI_JIT_RETRY ? m->jit_state : 0]);
        break;
    }
    default: out[0] = 0;
    }
}

// Left/right on a value row: returns 1 if something changed.
static int change(UiMenu *m, int item, int dir)
{
    switch (item) {
    case M_FPS: {
        int fi = ui_fps_step_index(m->game->fps_limit) - dir;   // right = higher fps
        if (fi < 0 || fi > 3)
            return 0;
        m->game->fps_limit = ui_fps_steps[fi];
        return 1;
    }
    case M_VOLUME: {
        int v = m->global->volume + dir * 10;
        if (v < 0 || v > 100)
            return 0;
        m->global->volume = v;
        return 1;
    }
    case M_SCREEN: {
        int v = m->global->screen + dir;
        if (v < 0 || v >= UI_SCREEN_N)
            return 0;
        m->global->screen = v;
        return 1;
    }
    case M_COUNTER: {
        int v = m->global->fps_corner + dir;
        if (v < 0 || v >= UI_FPS_N)
            return 0;
        m->global->fps_corner = v;
        return 1;
    }
    case M_CONFIRM: {
        int v = dir > 0;
        if (v == m->game->confirm_circle)
            return 0;
        m->game->confirm_circle = v;
        return 1;
    }
    case M_BEHIND: {
        int v = dir > 0;
        if (v == m->game->slow_down)
            return 0;
        m->game->slow_down = v;
        return 1;
    }
    case M_ENGINE: {
        int v = m->game->engine + dir;
        if (!m->engines || v < 0 || v >= UI_ENGINE_N)
            return 0;
        m->game->engine = v;
        return 1;
    }
    }
    return 0;
}

// Cross on a value row: the next value, wrapping around to the first.
static int cycle(UiMenu *m, int item)
{
    if (change(m, item, 1))
        return 1;
    int moved = 0;
    while (change(m, item, -1))
        moved = 1;
    return moved;
}

static int has_left(const UiMenu *m, int item)
{
    switch (item) {
    case M_FPS: return ui_fps_step_index(m->game->fps_limit) < 3;
    case M_VOLUME: return m->global->volume > 0;
    case M_SCREEN: return m->global->screen > 0;
    case M_COUNTER: return m->global->fps_corner > 0;
    case M_CONFIRM: return m->game->confirm_circle;
    case M_BEHIND: return m->game->slow_down;
    case M_ENGINE: return m->engines && m->game->engine > 0;
    }
    return 0;
}

static int has_right(const UiMenu *m, int item)
{
    switch (item) {
    case M_FPS: return ui_fps_step_index(m->game->fps_limit) > 0;
    case M_VOLUME: return m->global->volume < 100;
    case M_SCREEN: return m->global->screen < UI_SCREEN_N - 1;
    case M_COUNTER: return m->global->fps_corner < UI_FPS_N - 1;
    case M_CONFIRM: return !m->game->confirm_circle;
    case M_BEHIND: return !m->game->slow_down;
    case M_ENGINE: return m->engines && m->game->engine < UI_ENGINE_N - 1;
    }
    return 0;
}

static void draw_frame_behind(const UiMenu *m, float open)
{
    if (!m->frame_tex || m->frame_w <= 0 || m->frame_h <= 0)
        return;
    float s = fminf(1920.0f / m->frame_w, 1080.0f / m->frame_h);
    float w = m->frame_w * s, h = m->frame_h * s;
    float z = 1 - 0.04f * open;   // recede a little
    ui_push(0, 0, z, 960, 540, 1);
    ui_texture(m->frame_tex, 960 - w / 2, 540 - h / 2, w, h, m->frame_flip, 1, 1);
    // cheap blur: a few offset copies at low opacity, growing with the panel
    if (open > 0.05f) {
        static const float off[4][2] = {{-3, -2}, {3, 2}, {-2, 3}, {2, -3}};
        for (int i = 0; i < 4; i++)
            ui_texture(m->frame_tex, 960 - w / 2 + off[i][0] * open, 540 - h / 2 + off[i][1] * open, w, h, m->frame_flip, 1,
                       0.22f * open);
    }
    ui_pop();
    ui_rect(0, 0, 1920, 1080, 0, ui_rgba(6, 8, 18, 0.55f * open), ui_rgba(6, 8, 18, 0.55f * open));
}

static void draw_menu(const UiMenu *m, int sel, float sel_y, float open, float bump, int confirm, float confirm_a)
{
    draw_frame_behind(m, open);
    float px = -PANEL_W * (1 - ui_ease_out(open));
    ui_push(px, 0, 1, 0, 0, fminf(1, open * 1.4f));
    ui_shadow(0, 0, PANEL_W, 1080, 0, 60, ui_rgba(0, 0, 0, 0.5f));
    ui_rect(0, 0, PANEL_W, 1080, 0, ui_rgba(22, 24, 44, 0.94f), ui_rgba(14, 14, 30, 0.96f));
    ui_rect(PANEL_W - 2, 0, 2, 1080, 0, ui_rgba(130, 160, 255, 0.35f), ui_rgba(176, 120, 255, 0.25f));
    ui_text("Paused", 80, 140, 26, 600, UI_ACCENT, UI_LEFT, 0);
    ui_text(m->title && *m->title ? m->title : m->game_folder, 80, 200, 44, 700, UI_TEXT, UI_LEFT, PANEL_W - 140);
    if (m->engine) {
        UiColor c = m->engine == 'Z' ? UI_MZ : UI_MV;
        UiColor bg = c;
        bg.a = 0.22f;
        ui_rect(80, 222, 64, 32, 16, bg, bg);
        ui_text(m->engine == 'Z' ? "MZ" : "MV", 112, 246, 19, 700, c, UI_CENTER, 0);
    }
    // selection highlight (animated)
    // the gap above the quit rows, eased like the position (sel_y approaches the row, never reaches it)
    float gap = fminf(1, fmaxf(0, sel_y - (M_LIST - 1))) * 28;
    float hy = ROW_Y0 + sel_y * ROW_H + gap;
    ui_rect(48, hy, PANEL_W - 96, ROW_H - 10, 22, ui_rgba(122, 162, 255, 0.20f), ui_rgba(150, 120, 255, 0.16f));
    ui_border(48, hy, PANEL_W - 96, ROW_H - 10, 22, 2, ui_rgba(150, 182, 255, 0.7f));
    for (int i = 0; i < M_N; i++) {
        float y = ROW_Y0 + i * ROW_H + (i >= M_LIST ? 28 : 0);
        if (i == M_LIST)
            ui_rect(80, y - 20, PANEL_W - 160, 1.5f, 0, ui_rgba(255, 255, 255, 0.10f), ui_rgba(255, 255, 255, 0.10f));
        int is_sel = i == sel;
        UiColor lc = is_sel ? UI_TEXT : UI_DIM;
        if (i == M_QUIT || i == M_LIST)
            lc = is_sel ? ui_rgba(255, 150, 160, 1) : ui_rgba(200, 140, 150, 1);
        ui_text(k_labels[i], 80, y + 36, 28, is_sel ? 700 : 600, lc, UI_LEFT, 0);
        char v[64];
        value_of(m, i, v, sizeof v);
        if (!v[0])
            continue;
        float rx = PANEL_W - 84;
        UiColor arrow = UI_TEXT;
        arrow.a = is_sel ? 0.85f : 0.0f;
        UiColor off = arrow;
        off.a = is_sel ? 0.15f : 0;
        if (i == M_VOLUME) {
            // a bar
            float bw = 180, bx = rx - 30 - bw;
            ui_rect(bx, y + 21, bw, 10, 5, ui_rgba(255, 255, 255, 0.12f), ui_rgba(255, 255, 255, 0.12f));
            float f = m->global->volume / 100.0f;
            if (f > 0)
                ui_rect(bx, y + 21, bw * f, 10, 5, UI_ACCENT, UI_ACCENT2);
            ui_text(v, bx - 18, y + 36, 24, 700, is_sel ? UI_TEXT : UI_DIM, UI_RIGHT, 0);
            ui_text("\xE2\x97\x80", bx - 92, y + 35, 16, 700, has_left(m, i) ? arrow : off, UI_CENTER, 0);
            ui_text("\xE2\x96\xB6", rx, y + 35, 16, 700, has_right(m, i) ? arrow : off, UI_CENTER, 0);
            continue;
        }
        float vw = ui_text_width(v, 26, 700);
        if (i == M_JIT) {   // a status with an action on Cross, not a value to change
            ui_text(v, rx - 26, y + 36, 26, 700, is_sel ? UI_TEXT : UI_DIM, UI_RIGHT, 0);
            continue;
        }
        ui_text("\xE2\x96\xB6", rx, y + 35, 16, 700, has_right(m, i) ? arrow : off, UI_CENTER, 0);
        float sc = is_sel ? 1 + 0.08f * bump : 1;
        ui_push(0, 0, sc, rx - 26 - vw / 2, y + 26, 1);
        ui_text(v, rx - 26, y + 36, 26, 700, is_sel ? UI_TEXT : UI_DIM, UI_RIGHT, 0);
        ui_pop();
        ui_text("\xE2\x97\x80", rx - 52 - vw, y + 35, 16, 700, has_left(m, i) ? arrow : off, UI_CENTER, 0);
    }
    // note under the list
    const char *note = NULL;
    if (sel == M_FPS && m->engine == 'Z' && m->game->fps_limit < 60)
        note = "MZ games that cannot keep up may slow down.";
    else if (sel == M_FPS)
        note = "Fewer frames per second: steadier pacing, less heat and noise.";
    else if (sel == M_BEHIND)
        note = "Slow down: smooth, but busy scenes run slower.";
    else if (sel == M_CONFIRM)
        note = "Which button means OK in this game. Saved for this game.";
    else if (sel == M_SCREEN)
        note = "Sharp and integer scaling keep pixel art crisp.";
    else if (sel == M_ENGINE) {
        static char engine_note[160];
        const char *now = m->engine_now ? m->engine_now : "QuickJS";
        if (!strcmp(now, "JavaScriptCore"))
            now = "JSC";
        snprintf(engine_note, sizeof engine_note, m->engines ? "From the next start of this game. Now: %s." : "This build has one engine: %s.",
                 now);
        note = engine_note;
    }
    else if (sel == M_JIT && m->jit_state == UI_JIT_PASSED)
        note = "JIT code runs here: JavaScriptCore can be used.";
    else if (sel == M_JIT && m->jit_state == UI_JIT_FAILED)
        note = "JIT refused: games run on QuickJS. Cross: check again.";
    else if (sel == M_JIT && m->jit_state == UI_JIT_RETRY)
        note = "Checked again at the next start (Quit to game list).";
    else if (sel == M_JIT)
        note = "This build has one engine: no JIT check.";
    else if (sel == M_LIST || sel == M_QUIT)
        note = "Progress since your last save is lost.";
    if (note)
        ui_text(note, 80, 968, 21, 400, UI_FAINT, UI_LEFT, PANEL_W - 140);
    float hx = 80;
    hx += ui_hint(hx, 1030, UI_B_CROSS, "Select") + 34;
    hx += ui_hint(hx, 1030, UI_B_LEFT | UI_B_RIGHT, "Change") + 34;
    ui_hint(hx, 1030, UI_B_CIRCLE, "Resume");
    ui_pop();

    if (confirm_a > 0.001f) {
        float d = ui_ease_out(confirm_a);
        ui_rect(0, 0, 1920, 1080, 0, ui_rgba(4, 5, 12, 0.55f * d), ui_rgba(4, 5, 12, 0.55f * d));
        ui_push(0, 0, 0.92f + 0.08f * d, 960, 540, d);
        ui_shadow(590, 390, 740, 300, 32, 70, ui_rgba(0, 0, 0, 0.6f));
        ui_rect(590, 390, 740, 300, 32, ui_rgba(36, 38, 64, 1), ui_rgba(26, 26, 48, 1));
        ui_border(590, 390, 740, 300, 32, 1.5f, ui_rgba(255, 255, 255, 0.12f));
        ui_text(confirm == M_LIST ? "Quit to the game list?" : "Quit mvmz-ps4?", 960, 494, 40, 700, UI_TEXT, UI_CENTER, 0);
        ui_text("Progress since your last save is lost.", 960, 548, 24, 400, UI_DIM, UI_CENTER, 0);
        float hw = ui_hint_width(UI_B_CROSS, "Quit") + 48 + ui_hint_width(UI_B_CIRCLE, "Cancel");
        float hx2 = 960 - hw / 2;
        hx2 += ui_hint(hx2, 632, UI_B_CROSS, "Quit") + 48;
        ui_hint(hx2, 632, UI_B_CIRCLE, "Cancel");
        ui_pop();
    }
}

int ui_menu_run(const UiIO *io, UiMenu *m)
{
    UiInput in;
    memset(&in, 0, sizeof in);
    in.swallow = ~0u;   // the touchpad press that opened the menu
    int sel = 0, closing = 0, result = UI_MENU_RESUME, confirm = 0;
    float open = 0, sel_y = 0, bump = 0, confirm_a = 0;
    UiGlobal g0 = *m->global;
    UiGame s0 = *m->game;
    double last = io->now(io->ud);
    for (;;) {
        double now = io->now(io->ud);
        float dt = (float)(now - last);
        dt = dt < 0 ? 0 : dt > 0.1f ? 0.1f : dt;
        last = now;
        ui_input_update(&in, io->buttons(io->ud), now);
        unsigned p = in.pressed;
        if (closing) {
            open -= dt / 0.18f;
            if (open <= 0)
                break;
        } else {
            open = fminf(1, open + dt / 0.24f);
            if (confirm) {
                if (p & UI_B_CROSS) {
                    result = confirm == M_LIST ? UI_MENU_QUIT_TO_LIST : UI_MENU_QUIT_APP;
                    break;
                }
                if (p & UI_B_CIRCLE)
                    confirm = 0;
            } else {
                if (p & (UI_B_CIRCLE | UI_B_TOUCHPAD | UI_B_OPTIONS))
                    closing = 1;
                if ((p & UI_B_DOWN) && sel < M_N - 1)
                    sel++;
                if ((p & UI_B_UP) && sel > 0)
                    sel--;
                int dir = (p & UI_B_RIGHT) ? 1 : (p & UI_B_LEFT) ? -1 : 0;
                if (dir && change(m, sel, dir)) {
                    bump = 1;
                    if (m->apply)
                        m->apply(m->apply_ud);
                }
                if (p & UI_B_CROSS) {
                    if (sel == M_RESUME)
                        closing = 1;
                    else if (sel == M_LIST || sel == M_QUIT)
                        confirm = sel;
                    else if (sel == M_JIT) {
                        if (m->jit_state == UI_JIT_FAILED && m->jit_retry && m->jit_retry(m->apply_ud) == 0) {
                            m->jit_state = UI_JIT_RETRY;
                            bump = 1;
                        }
                    } else if (cycle(m, sel)) {
                        bump = 1;
                        if (m->apply)
                            m->apply(m->apply_ud);
                    }
                }
            }
        }
        sel_y = ui_approach(sel_y, (float)sel, 22, dt);
        bump = ui_approach(bump, 0, 12, dt);
        confirm_a = ui_approach(confirm_a, confirm ? 1.0f : 0.0f, 16, dt);
        int w, h;
        io->begin(io->ud, &w, &h);
        ui_begin(w, h);
        ui_clear(ui_rgba(0, 0, 0, 1));
        draw_menu(m, sel, sel_y, open < 0 ? 0 : open, bump, confirm, confirm_a);
        ui_end();
        ui_text_cache_trim();
        if (io->present(io->ud)) {
            result = UI_MENU_QUIT_APP;
            break;
        }
    }
    if (memcmp(&g0, m->global, sizeof g0))
        ui_global_save(m->global);
    if (memcmp(&s0, m->game, sizeof s0))
        ui_game_save(m->game_folder, m->game);
    return result;
}

void ui_fps_counter(int corner, double fps, double frame_ms)
{
    if (corner == UI_FPS_OFF)
        return;
    char a[32], b[32];
    snprintf(a, sizeof a, "%.0f fps", fps);
    snprintf(b, sizeof b, "%.1f ms", frame_ms);
    float w = 24 + ui_text_width(a, 24, 700) + 14 + ui_text_width(b, 20, 400) + 24, h = 46;
    float x = (corner == UI_FPS_TL || corner == UI_FPS_BL) ? 24 : 1920 - 24 - w;
    float y = (corner == UI_FPS_TL || corner == UI_FPS_TR) ? 24 : 1080 - 24 - h;
    ui_rect(x, y, w, h, 23, ui_rgba(8, 10, 22, 0.72f), ui_rgba(8, 10, 22, 0.72f));
    UiColor c = fps >= 57 ? ui_rgba(120, 230, 160, 1) : fps >= 28 ? UI_WARN : UI_BAD;
    float tx = x + 24;
    tx += ui_text(a, tx, y + 31, 24, 700, c, UI_LEFT, 0) + 14;
    ui_text(b, tx, y + 31, 20, 400, UI_DIM, UI_LEFT, 0);
}

// word-wraps text into lines of at most max_w; draws them from y, line height lh; returns lines
static int wrap_draw(const char *text, float x, float y, float max_w, float px, float lh, UiColor c, int max_lines)
{
    char line[512];
    int lines = 0;
    const char *p = text;
    while (*p && lines < max_lines) {
        if (*p == '\n') {
            p++;
            lines++;
            continue;
        }
        size_t best = 0, i = 0;
        while (p[i] && p[i] != '\n' && i < sizeof line - 1) {
            size_t j = i;
            while (p[j] && p[j] != ' ' && p[j] != '\n' && j < sizeof line - 1)
                j++;
            memcpy(line, p, j);
            line[j] = 0;
            if (ui_text_width(line, px, 400) > max_w && best)
                break;
            best = j;
            if (ui_text_width(line, px, 400) > max_w)
                break;   // one long word: it is cut by the ellipsis
            i = j;
            while (p[i] == ' ')
                i++;
        }
        if (!best)
            best = i ? i : 1;
        memcpy(line, p, best);
        line[best] = 0;
        ui_text(line, x, y + lines * lh, px, 400, c, UI_LEFT, max_w);
        lines++;
        p += best;
        while (*p == ' ')
            p++;
        if (*p == '\n')
            p++;
    }
    return lines;
}

void ui_error_screen(const UiIO *io, const char *title, const char *message)
{
    UiInput in;
    memset(&in, 0, sizeof in);
    in.swallow = ~0u;
    double t0 = io->now(io->ud);
    for (;;) {
        double now = io->now(io->ud);
        ui_input_update(&in, io->buttons(io->ud), now);
        if (in.pressed & (UI_B_CROSS | UI_B_CIRCLE))
            break;
        float k = ui_ease_out((float)(now - t0) / 0.5f);
        int w, h;
        io->begin(io->ud, &w, &h);
        ui_begin(w, h);
        ui_clear(ui_rgba(0, 0, 0, 1));
        ui_draw_background(now - t0, 1);
        ui_push(0, (1 - k) * 30, 1, 0, 0, k);
        ui_shadow(260, 200, 1400, 680, 36, 70, ui_rgba(0, 0, 0, 0.55f));
        ui_rect(260, 200, 1400, 680, 36, ui_rgba(40, 30, 50, 0.95f), ui_rgba(26, 20, 36, 0.95f));
        ui_border(260, 200, 1400, 680, 36, 1.5f, ui_rgba(255, 120, 130, 0.35f));
        ui_text("The game stopped with an error", 340, 300, 44, 700, UI_TEXT, UI_LEFT, 1240);
        ui_text(title, 340, 352, 26, 600, UI_BAD, UI_LEFT, 1240);
        wrap_draw(message, 340, 420, 1240, 24, 36, UI_DIM, 10);
        ui_text("The full log is in /data/mvmz-ps4/log.txt", 340, 830, 22, 400, UI_FAINT, UI_LEFT, 0);
        ui_hint(1360, 830, UI_B_CROSS, "Game list");
        ui_pop();
        ui_end();
        ui_text_cache_trim();
        if (io->present(io->ud))
            break;
    }
}
