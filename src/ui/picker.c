// Game picker (see ui.h): a carousel of the games in /data/mvmz-ps4/games with per-game settings
// (FPS limit, confirm button), background music, and animated transitions.
#include <dirent.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "version.h"
#include "host/fileio.h"
#include "host/log.h"
#include "js/runtime.h"
#include "ui/music.h"
#include "ui/ui.h"

#define MAX_GAMES 256
#define TILE 300.0f
#define GAP 64.0f
#define TILE_Y 250.0f   // top of a tile at rest

typedef struct {
    char folder[256];
    char title[256];
    char base[700];   // folder with index.html
    int engine;       // 'V' MV, 'Z' MZ, 0 unknown
    int ok;
    char problem[128];
    long long last;
    UiImage icon;
    int icon_tried;
    UiGame set;
    UiColor c1, c2;   // generated tile colours
    char initials[16];
} Game;

static Game g_games[MAX_GAMES];
static int g_n;

// ------------------------------------------------------------------ scanning
// Value of the string field `key` in JSON text (first occurrence), decoded to UTF-8.
static int json_string(const char *text, const char *key, char *out, size_t sz)
{
    char pat[64];
    snprintf(pat, sizeof pat, "\"%s\"", key);
    const char *p = strstr(text, pat);
    if (!p)
        return -1;
    p += strlen(pat);
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
        p++;
    if (*p++ != ':')
        return -1;
    while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')
        p++;
    if (*p++ != '"')
        return -1;
    size_t o = 0;
    while (*p && *p != '"' && o + 5 < sz) {
        unsigned cp = (unsigned char)*p++;
        if (cp == '\\') {
            char e = *p++;
            switch (e) {
            case 'n': cp = ' '; break;
            case 't': cp = ' '; break;
            case 'r': cp = ' '; break;
            case 'b': case 'f': cp = ' '; break;
            case 'u': {
                unsigned v = 0;
                for (int i = 0; i < 4 && *p; i++, p++)
                    v = v * 16 + (unsigned)(*p >= 'a' ? *p - 'a' + 10 : *p >= 'A' ? *p - 'A' + 10 : *p - '0');
                if (v >= 0xD800 && v < 0xDC00 && p[0] == '\\' && p[1] == 'u') {
                    unsigned lo = 0;
                    p += 2;
                    for (int i = 0; i < 4 && *p; i++, p++)
                        lo = lo * 16 + (unsigned)(*p >= 'a' ? *p - 'a' + 10 : *p >= 'A' ? *p - 'A' + 10 : *p - '0');
                    v = 0x10000 + ((v - 0xD800) << 10) + (lo - 0xDC00);
                }
                cp = v;
                if (cp < 0x80)
                    break;
                if (cp < 0x800) {
                    out[o++] = (char)(0xC0 | (cp >> 6));
                } else if (cp < 0x10000) {
                    out[o++] = (char)(0xE0 | (cp >> 12));
                    out[o++] = (char)(0x80 | ((cp >> 6) & 63));
                } else {
                    out[o++] = (char)(0xF0 | (cp >> 18));
                    out[o++] = (char)(0x80 | ((cp >> 12) & 63));
                    out[o++] = (char)(0x80 | ((cp >> 6) & 63));
                }
                cp = 0x80 | (cp & 63);
                break;
            }
            default: cp = (unsigned char)e;
            }
        }
        out[o++] = (char)cp;
    }
    out[o] = 0;
    // trim
    while (o > 0 && out[o - 1] == ' ')
        out[--o] = 0;
    size_t s = 0;
    while (out[s] == ' ')
        s++;
    if (s)
        memmove(out, out + s, o - s + 1);
    return out[0] ? 0 : -1;
}

static char *read_text(const char *path)
{
    size_t len;
    uint8_t *d = mvmz_read_file(path, &len);
    if (!d)
        return NULL;
    char *s = realloc(d, len + 1);
    if (!s) {
        free(d);
        return NULL;
    }
    s[len] = 0;
    return s;
}

static void game_title(Game *g)
{
    char path[900];
    char *t;
    snprintf(path, sizeof path, "%s/data/System.json", g->base);
    if ((t = read_text(path))) {
        int ok = json_string(t, "gameTitle", g->title, sizeof g->title) == 0;
        free(t);
        if (ok)
            return;
    }
    // NW.js manifest: window.title, in the game folder or next to index.html
    const char *dirs[2] = {g->base, NULL};
    char root[700];
    snprintf(root, sizeof root, "%s", g->base);
    char *slash = strrchr(root, '/');
    if (slash && !strcmp(slash, "/www")) {
        *slash = 0;
        dirs[1] = root;
    }
    for (int i = 0; i < 2 && dirs[i]; i++) {
        snprintf(path, sizeof path, "%s/package.json", dirs[i]);
        if ((t = read_text(path))) {
            int ok = json_string(t, "title", g->title, sizeof g->title) == 0;
            free(t);
            if (ok)
                return;
        }
    }
    snprintf(path, sizeof path, "%s/index.html", g->base);
    if ((t = read_text(path))) {
        char *a = strstr(t, "<title>"), *b = a ? strstr(a, "</title>") : NULL;
        if (a && b && b - a > 7 && b - a - 7 < (long)sizeof g->title) {
            memcpy(g->title, a + 7, (size_t)(b - a - 7));
            g->title[b - a - 7] = 0;
        }
        free(t);
        if (g->title[0])
            return;
    }
    snprintf(g->title, sizeof g->title, "%s", g->folder);
}

static void hsv(float h, float s, float v, UiColor *c)
{
    float r = fabsf(fmodf(h * 6 + 0, 6) - 3) - 1, gg = 2 - fabsf(fmodf(h * 6 + 4, 6) - 3), b = 2 - fabsf(fmodf(h * 6 + 2, 6) - 3);
    r = r < 0 ? 0 : r > 1 ? 1 : r;
    gg = gg < 0 ? 0 : gg > 1 ? 1 : gg;
    b = b < 0 ? 0 : b > 1 ? 1 : b;
    c->r = v * (1 - s + s * r);
    c->g = v * (1 - s + s * gg);
    c->b = v * (1 - s + s * b);
    c->a = 1;
}

static void game_style(Game *g)
{
    unsigned h = 2166136261u;
    for (const char *p = g->folder; *p; p++)
        h = (h ^ (unsigned char)*p) * 16777619u;
    float hue = (h % 1000) / 1000.0f;
    hsv(hue, 0.55f, 0.62f, &g->c1);
    hsv(fmodf(hue + 0.12f, 1), 0.65f, 0.32f, &g->c2);
    // initials: first character of the first two words (ASCII upper-cased; any UTF-8 kept whole)
    int n = 0, words = 0;
    const char *p = g->title;
    while (*p && words < 2 && n < 12) {
        while (*p == ' ' || *p == '-' || *p == '_' || *p == ':')
            p++;
        if (!*p)
            break;
        int len = ((unsigned char)*p < 0x80) ? 1 : ((unsigned char)*p >= 0xF0) ? 4 : ((unsigned char)*p >= 0xE0) ? 3 : 2;
        for (int i = 0; i < len && p[i]; i++)
            g->initials[n++] = (len == 1 && p[i] >= 'a' && p[i] <= 'z') ? (char)(p[i] - 32) : p[i];
        words++;
        if (len > 1)
            break;   // one CJK character is enough
        while (*p && *p != ' ' && *p != '-' && *p != '_' && *p != ':')
            p++;
    }
    g->initials[n] = 0;
}

static int game_cmp(const void *a, const void *b)
{
    const Game *x = a, *y = b;
    if (x->ok != y->ok)
        return y->ok - x->ok;
    if (x->last != y->last)
        return x->last < y->last ? 1 : -1;
    return strcmp(x->title, y->title);
}

static void scan(const char *dir)
{
    for (int i = 0; i < g_n; i++)
        ui_image_free(&g_games[i].icon);
    g_n = 0;
    DIR *d = opendir(dir);
    if (!d)
        return;
    struct dirent *de;
    while ((de = readdir(d)) && g_n < MAX_GAMES) {
        if (de->d_name[0] == '.')
            continue;
        char path[700];
        snprintf(path, sizeof path, "%s/%s", dir, de->d_name);
        if (mvmz_file_exists(path) != 2)
            continue;
        Game *g = &g_games[g_n++];
        memset(g, 0, sizeof *g);
        snprintf(g->folder, sizeof g->folder, "%s", de->d_name);
        if (strchr(de->d_name, '\\')) {
            // a separator to the path rules: the game's folder would not be the folder it names
            snprintf(g->title, sizeof g->title, "%s", g->folder);
            snprintf(g->problem, sizeof g->problem, "The folder name has a backslash (\\): rename the folder");
        } else if (mvmz_runtime_find_index(path, g->base, sizeof g->base) == 0) {
            g->ok = 1;
            char p[900];
            snprintf(p, sizeof p, "%s/js/rmmz_core.js", g->base);
            if (mvmz_file_exists(p) == 1)
                g->engine = 'Z';
            else {
                snprintf(p, sizeof p, "%s/js/rpg_core.js", g->base);
                if (mvmz_file_exists(p) == 1)
                    g->engine = 'V';
            }
            game_title(g);
        } else {
            snprintf(g->title, sizeof g->title, "%s", g->folder);
            snprintf(g->problem, sizeof g->problem, "No index.html here or in www/: not an RPG Maker MV/MZ game");
        }
        g->last = ui_history_get(g->folder);
        ui_game_load(g->folder, &g->set);
        game_style(g);
        mvmz_log("picker: %s: %s, %s%s", g->folder, g->engine == 'Z' ? "MZ" : g->engine == 'V' ? "MV" : "?",
                 g->ok ? "ok" : "not a game", g->ok ? "" : "");
    }
    closedir(d);
    qsort(g_games, (size_t)g_n, sizeof *g_games, game_cmp);
}

static void load_icon(Game *g)
{
    if (g->icon_tried || !g->ok)
        return;
    g->icon_tried = 1;
    char p[900];
    snprintf(p, sizeof p, "%s/icon/icon.png", g->base);
    g->icon = ui_image_file(p);
}

int ui_game_info(const char *games_dir, const char *folder, char *title, int tsz, int *engine)
{
    Game g;
    memset(&g, 0, sizeof g);
    snprintf(g.folder, sizeof g.folder, "%s", folder);
    char path[700];
    snprintf(path, sizeof path, "%s/%s", games_dir, folder);
    if (strchr(folder, '\\') || mvmz_runtime_find_index(path, g.base, sizeof g.base) != 0)
        return -1;
    char p[900];
    snprintf(p, sizeof p, "%s/js/rmmz_core.js", g.base);
    *engine = mvmz_file_exists(p) == 1 ? 'Z' : 0;
    if (!*engine) {
        snprintf(p, sizeof p, "%s/js/rpg_core.js", g.base);
        *engine = mvmz_file_exists(p) == 1 ? 'V' : 0;
    }
    game_title(&g);
    snprintf(title, (size_t)tsz, "%s", g.title);
    return 0;
}

// ------------------------------------------------------------------ drawing
static void engine_badge(float x, float y, int engine, float alpha)
{
    if (!engine)
        return;
    UiColor c = engine == 'Z' ? UI_MZ : UI_MV;
    UiColor tint = c;
    tint.a = 0.24f * alpha;
    // solid underneath, so it reads on top of icons too
    ui_rect(x, y, 64, 34, 17, ui_rgba(12, 14, 28, 0.92f * alpha), ui_rgba(12, 14, 28, 0.92f * alpha));
    ui_rect(x, y, 64, 34, 17, tint, tint);
    c.a = alpha;
    ui_text(engine == 'Z' ? "MZ" : "MV", x + 32, y + 25, 20, 700, c, UI_CENTER, 0);
}

static void draw_tile(Game *g, float cx, float top, float s, float alpha, float glow)
{
    float w = TILE * s, h = TILE * s, x = cx - w / 2, y = top + (TILE - h) / 2;
    float rad = 34 * s;
    if (glow > 0.01f) {
        UiColor gc = UI_ACCENT;
        gc.a = 0.55f * glow * alpha;
        ui_shadow(x - 6, y - 6, w + 12, h + 12, rad + 6, 46, gc);
    }
    ui_shadow(x, y + 18 * s, w, h, rad, 50, ui_rgba(0, 0, 0, 0.55f * alpha));
    if (g->icon.tex) {
        ui_rect(x, y, w, h, rad, ui_rgba(20, 22, 36, alpha), ui_rgba(20, 22, 36, alpha));
        ui_image(&g->icon, x, y, w, h, rad, alpha * (g->ok ? 1 : 0.4f));
    } else {
        UiColor a = g->c1, b = g->c2;
        a.a = b.a = alpha * (g->ok ? 1 : 0.35f);
        ui_rect(x, y, w, h, rad, a, b);
        // soft highlight
        ui_rect(x, y, w, h * 0.5f, rad, ui_rgba(255, 255, 255, 0.10f * alpha), ui_rgba(255, 255, 255, 0));
        ui_text(g->initials, cx, y + h * 0.60f, 104 * s, 700, ui_rgba(255, 255, 255, 0.92f * alpha), UI_CENTER, w - 30);
    }
    // inner edge
    ui_border(x, y, w, h, rad, 1.5f, ui_rgba(255, 255, 255, 0.10f * alpha));
    if (glow > 0.01f)
        ui_border(x - 5, y - 5, w + 10, h + 10, rad + 5, 3.5f, ui_rgba(150, 182, 255, glow * alpha));
    if (g->ok)
        engine_badge(x + w - 64 - 16 * s, y + 16 * s, g->engine, alpha);
    else {
        ui_rect(x + 16 * s, y + 16 * s, 44, 44, 22, ui_rgba(255, 196, 92, 0.25f * alpha), ui_rgba(255, 196, 92, 0.25f * alpha));
        ui_text("!", x + 16 * s + 22, y + 16 * s + 34, 30, 700, UI_WARN, UI_CENTER, 0);
    }
}

typedef struct {
    float scroll;            // carousel position (index of the centred tile, fractional)
    float focus_y;           // 0 carousel, 1 FPS row, 2 confirm row (animated)
    float row_hl[3];         // highlight amount per row
    float dialog;            // quit dialog 0..1
    float intro;             // seconds since start
    float launch;            // seconds since launch (-1: not launching)
    float value_bump[2];     // settings value change pulse
} Anim;

static void setting_pill(float x, float y, float w, const char *label, const char *value, float hl, float bump, int can_left,
                         int can_right)
{
    UiColor bg = ui_rgba(255, 255, 255, 0.06f + 0.08f * hl);
    ui_rect(x, y, w, 64, 32, bg, bg);
    if (hl > 0.01f) {
        UiColor ac = UI_ACCENT;
        ac.a = hl;
        ui_border(x, y, w, 64, 32, 2.5f, ac);
    }
    ui_text(label, x + 30, y + 41, 24, 600, UI_DIM, UI_LEFT, 0);
    float vx = x + w - 40;
    UiColor arrow = UI_TEXT;
    arrow.a = 0.25f + 0.6f * hl;
    UiColor arrow_off = arrow;
    arrow_off.a = 0.12f;
    float vw = ui_text_width(value, 26, 700);
    ui_text("\xE2\x96\xB6", vx, y + 41, 18, 700, can_right ? arrow : arrow_off, UI_CENTER, 0);
    ui_push(0, 0, 1 + 0.08f * bump, vx - 28 - vw / 2, y + 32, 1);
    ui_text(value, vx - 28 - vw / 2, y + 42, 26, 700, UI_TEXT, UI_CENTER, 0);
    ui_pop();
    ui_text("\xE2\x97\x80", vx - 56 - vw, y + 41, 18, 700, can_left ? arrow : arrow_off, UI_CENTER, 0);
}

// ------------------------------------------------------------------ splash, watermark
// Boot splash timeline (seconds): black (the game scan happens here), text fades in, holds, then
// fades out while the picker's own fade-in from black starts.
#define SPLASH_BLACK 0.3f
#define SPLASH_IN 0.8f      // fade-in length
#define SPLASH_OUT_AT 1.4f  // the picker starts fading in here
#define SPLASH_OUT 0.6f     // text fade-out length
#define SPLASH_END (SPLASH_OUT_AT + SPLASH_OUT)

static int g_splash;
static char g_logo_path[512];
static UiImage g_logo;

void ui_picker_splash(int on)
{
    g_splash = on;
}

void ui_picker_logo(const char *png_path)
{
    snprintf(g_logo_path, sizeof g_logo_path, "%s", png_path ? png_path : "");
}

static float splash_text_alpha(float sp)
{
    if (sp < SPLASH_BLACK)
        return 0;
    if (sp < SPLASH_BLACK + SPLASH_IN)
        return ui_ease_in_out((sp - SPLASH_BLACK) / SPLASH_IN);
    if (sp < SPLASH_OUT_AT)
        return 1;
    if (sp < SPLASH_END)
        return 1 - ui_ease_in_out((sp - SPLASH_OUT_AT) / SPLASH_OUT);
    return 0;
}

static void draw_splash(float alpha)
{
    if (alpha <= 0)
        return;
    const float base = 566;   // text baseline, centred on 1080
    if (g_logo.tex) {
        float lh = 180, lw = g_logo.h ? lh * g_logo.w / g_logo.h : lh;
        ui_image(&g_logo, 960 - lw / 2, base - 44 - 28 - lh, lw, lh, 0, alpha);
    }
    ui_text("made by igi4474", 960, base, 40, 600, ui_rgba(244, 245, 252, alpha), UI_CENTER, 0);
}

// "igi4474" in the top-right corner, above the game count; the logo, if any, to its left
static void draw_watermark(float alpha)
{
    if (alpha <= 0)
        return;
    const float right = 1824, base = 66, px = 22;
    float tw = ui_text("igi4474", right, base, px, 600, ui_rgba(244, 245, 252, 0.6f * alpha), UI_RIGHT, 0);
    if (g_logo.tex) {
        float lh = 30, lw = g_logo.h ? lh * g_logo.w / g_logo.h : lh;
        ui_image(&g_logo, right - tw - 10 - lw, base - 23, lw, lh, 0, 0.6f * alpha);
    }
}

static void draw_picker(const char *games_dir, int sel, int focus, const Anim *a, double t, int mode)
{
    float intro = ui_ease_out(a->intro / 0.9f);
    float launch = a->launch < 0 ? 0 : a->launch;
    float out = ui_ease_in_out(launch / 0.75f);   // 0..1 while launching
    ui_draw_background(t, 1);
    float ui_alpha = intro * (1 - out);
    // header
    ui_push(0, (1 - intro) * -30, 1, 0, 0, ui_alpha);
    float hx = 96;
    hx += ui_text("mvmz", hx, 128, 60, 700, UI_TEXT, UI_LEFT, 0);
    ui_text("ps4", hx + 10, 128, 60, 700, UI_ACCENT, UI_LEFT, 0);
    ui_text("RPG Maker MV \xC2\xB7 MZ", 98, 172, 24, 600, UI_FAINT, UI_LEFT, 0);
    if (g_n) {
        char cnt[64];
        int ok = 0;
        for (int i = 0; i < g_n; i++)
            ok += g_games[i].ok;
        snprintf(cnt, sizeof cnt, "%d game%s", ok, ok == 1 ? "" : "s");
        ui_text(cnt, 1824, 128, 26, 600, UI_DIM, UI_RIGHT, 0);
    }
    draw_watermark(1);
    ui_pop();

    if (!g_n) {
        // empty state
        ui_push(0, (1 - intro) * 40, 1, 0, 0, ui_alpha);
        ui_shadow(460, 350, 1000, 400, 36, 60, ui_rgba(0, 0, 0, 0.45f));
        ui_rect(460, 330, 1000, 400, 36, ui_rgba(34, 36, 62, 0.97f), ui_rgba(24, 24, 46, 0.97f));
        ui_border(460, 330, 1000, 400, 36, 1.5f, ui_rgba(255, 255, 255, 0.10f));
        ui_text("No games yet", 960, 430, 52, 700, UI_TEXT, UI_CENTER, 0);
        ui_text("Copy each game into its own folder in", 960, 500, 28, 400, UI_DIM, UI_CENTER, 0);
        char p[600];
        snprintf(p, sizeof p, "%s/<game>/", games_dir);
        ui_text(p, 960, 560, 30, 600, UI_ACCENT, UI_CENTER, 940);
        ui_text("the folder that holds index.html (or www/index.html), as in a Windows deployment", 960, 640, 22, 400,
                UI_FAINT, UI_CENTER, 940);
        ui_pop();
        ui_push(0, 0, 1, 0, 0, ui_alpha);
        float x = 96;
        x += ui_hint(x, 1030, UI_B_TRIANGLE, "Refresh") + 44;
        ui_hint(x, 1030, UI_B_CIRCLE, "Quit");
        ui_pop();
        return;
    }

    // carousel
    float step = TILE + GAP;
    for (int pass = 0; pass < 2; pass++)   // unselected first, the selected tile on top
        for (int i = 0; i < g_n; i++) {
            int is_sel = i == sel;
            if (is_sel != pass)
                continue;
            float off = i - a->scroll;
            float ad = fabsf(off);
            if (ad > 4.5f)
                continue;
            float near = ad < 1 ? 1 - ad : 0;
            float s = 0.86f + 0.22f * near;
            // spread neighbours a little away from the big centre tile
            float cx = 960 + off * step + (off > 0 ? 1 : -1) * 40 * (ad < 1 ? ad : 1);
            float alpha = 1 - 0.5f * (ad < 1.5f ? ad / 1.5f : 1);
            float stagger = ui_ease_out((a->intro - 0.08f * (ad < 4 ? ad : 4)) / 0.8f);
            float top = TILE_Y + (1 - stagger) * 80 - (is_sel ? 8 * (1 - a->focus_y / 2) : 0);
            float glow = is_sel ? (0.75f + 0.25f * sinf((float)t * 2.4f)) * (1 - a->focus_y / 2) : 0;
            if (is_sel && launch > 0) {   // zoom the chosen tile
                float z = ui_ease_in_out(launch / 0.75f);
                s *= 1 + 0.5f * z;
                top += (540 - TILE / 2 - top) * z;
                alpha *= 1 - z * z;
            } else
                alpha *= ui_alpha;
            alpha *= stagger;
            if (cx + TILE < -50 || cx - TILE > 1970)
                continue;
            load_icon(&g_games[i]);
            draw_tile(&g_games[i], cx, top, s, alpha, glow);
        }

    // details of the selected game
    Game *g = &g_games[sel];
    ui_push(0, (1 - intro) * 30, 1, 0, 0, ui_alpha);
    ui_text(g->title, 960, 700, 54, 700, UI_TEXT, UI_CENTER, 1500);
    char meta[300], ago[64];
    if (g->ok) {
        ui_ago(g->last, ago, sizeof ago);
        snprintf(meta, sizeof meta, "%s   \xC2\xB7   %s", ago, g->folder);
        float mw = ui_text_width(meta, 24, 400) + (g->engine ? 84 : 0);
        float mx = 960 - mw / 2;
        if (g->engine) {
            engine_badge(mx, 728, g->engine, 1);
            mx += 84;
        }
        ui_text(meta, mx, 754, 24, 400, UI_DIM, UI_LEFT, 0);
    } else
        ui_text(g->problem, 960, 754, 24, 600, UI_WARN, UI_CENTER, 1500);

    if (g->ok) {
        // per-game settings
        char fps[16];
        snprintf(fps, sizeof fps, "%d", g->set.fps_limit);
        int fi = ui_fps_step_index(g->set.fps_limit);
        float w = 420, gap = 32, x0 = 960 - w - gap / 2;
        setting_pill(x0, 812, w, "FPS limit", fps, a->row_hl[1], a->value_bump[0], fi < 3, fi > 0);
        setting_pill(x0 + w + gap, 812, w, "Confirm", g->set.confirm_circle ? "Circle" : "Cross", a->row_hl[2],
                     a->value_bump[1], g->set.confirm_circle, !g->set.confirm_circle);
        if (focus == 1 && g->set.fps_limit < 60 && g->engine == 'Z')
            ui_text("MZ runs at most two updates per frame: a heavy game may slow down below 60", 960, 916, 21, 400, UI_FAINT,
                    UI_CENTER, 0);
        else if (focus == 1)
            ui_text("Applies when the game starts; change it in game from the touchpad menu", 960, 916, 21, 400, UI_FAINT,
                    UI_CENTER, 0);
        else if (focus == 2)
            ui_text("Which button means OK in this game (Circle is the Japanese layout)", 960, 916, 21, 400, UI_FAINT, UI_CENTER,
                    0);
    }
    ui_pop();

    // hints
    ui_push(0, 0, 1, 0, 0, ui_alpha);
    float x = 96;
    if (focus == 0) {
        if (g->ok)
            x += ui_hint(x, 1030, UI_B_CROSS, "Start") + 40;
        x += ui_hint(x, 1030, UI_B_LEFT | UI_B_RIGHT, "Choose") + 40;
        if (g->ok)
            x += ui_hint(x, 1030, UI_B_UP | UI_B_DOWN, "Settings") + 40;
    } else {
        x += ui_hint(x, 1030, UI_B_LEFT | UI_B_RIGHT, "Change") + 40;
        x += ui_hint(x, 1030, UI_B_UP | UI_B_DOWN, "Move") + 40;
        x += ui_hint(x, 1030, UI_B_CROSS, "Start") + 40;
    }
    x += ui_hint(x, 1030, UI_B_TRIANGLE, "Refresh") + 40;
    ui_hint(x, 1030, UI_B_CIRCLE, "Quit");
    ui_text("In game: touchpad for the menu   \xC2\xB7   v" MVMZ_VERSION, 1824, 1030, 22, 400, UI_FAINT, UI_RIGHT, 0);
    ui_pop();

    // quit dialog
    if (a->dialog > 0.001f) {
        float d = ui_ease_out(a->dialog);
        ui_rect(0, 0, 1920, 1080, 0, ui_rgba(4, 5, 12, 0.6f * d), ui_rgba(4, 5, 12, 0.6f * d));
        ui_push(0, 0, 0.92f + 0.08f * d, 960, 540, d);
        ui_shadow(610, 380, 700, 320, 32, 70, ui_rgba(0, 0, 0, 0.6f));
        ui_rect(610, 380, 700, 320, 32, ui_rgba(36, 38, 64, 1), ui_rgba(26, 26, 48, 1));
        ui_border(610, 380, 700, 320, 32, 1.5f, ui_rgba(255, 255, 255, 0.12f));
        ui_text("Quit mvmz-ps4?", 960, 490, 44, 700, UI_TEXT, UI_CENTER, 0);
        ui_text("You return to the PS4 home screen.", 960, 546, 24, 400, UI_DIM, UI_CENTER, 0);
        float hw = ui_hint_width(UI_B_CROSS, "Quit") + 48 + ui_hint_width(UI_B_CIRCLE, "Cancel");
        float hx2 = 960 - hw / 2;
        hx2 += ui_hint(hx2, 640, UI_B_CROSS, "Quit") + 48;
        ui_hint(hx2, 640, UI_B_CIRCLE, "Cancel");
        ui_pop();
    }
    (void)mode;
    // fade to black when launching
    if (out > 0)
        ui_rect(0, 0, 1920, 1080, 0, ui_rgba(0, 0, 0, out), ui_rgba(0, 0, 0, out));
    // fade in from black
    if (a->intro < 0.6f) {
        float k = 1 - a->intro / 0.6f;
        ui_rect(0, 0, 1920, 1080, 0, ui_rgba(0, 0, 0, k), ui_rgba(0, 0, 0, k));
    }
}

// ------------------------------------------------------------------ loop
int ui_picker_run(const UiIO *io, const char *games_dir, char *out, int outsz)
{
    int w, h;
    float sp = -1;   // splash time in seconds; < 0: no splash
    double t_black = 0;
    if (g_splash) {
        // the splash's first black frame goes up before the scan, which then costs no extra time
        io->begin(io->ud, &w, &h);
        ui_begin(w, h);
        ui_clear(ui_rgba(0, 0, 0, 1));
        ui_end();
        io->present(io->ud);
        t_black = io->now(io->ud);
    }
    if (g_logo_path[0] && !g_logo.tex)
        g_logo = ui_image_file(g_logo_path);
    scan(games_dir);
    mvmz_log("picker: %d folder(s) in %s", g_n, games_dir);
    UiInput in;
    memset(&in, 0, sizeof in);
    in.swallow = ~0u;   // buttons held at start (e.g. Cross from the PS4 menu) do nothing
    Anim a;
    memset(&a, 0, sizeof a);
    a.launch = -1;
    int sel = 0, focus = 0, dialog = 0, result = -1;
    double t0 = io->now(io->ud), last = t0;
    if (g_splash) {
        double spent = t0 - t_black;   // the scan (and logo) time is the splash's black part
        sp = spent < SPLASH_BLACK ? (float)spent : SPLASH_BLACK;
        g_splash = 0;
        mvmz_log("picker: boot splash (scan %.0f ms)", spent * 1000);
    }
    for (;;) {
        double now = io->now(io->ud);
        float dt = (float)(now - last);
        if (dt < 0)
            dt = 0;
        if (dt > 0.1f)
            dt = 0.1f;
        last = now;
        ui_input_update(&in, io->buttons(io->ud), now);
        unsigned p = in.pressed;
        if (sp >= 0) {
            sp += dt;
            if (p && sp < SPLASH_OUT_AT) {
                sp = SPLASH_OUT_AT;   // any button skips to the fade into the picker
                in.swallow = ~0u;     // ... and does nothing in the picker
            }
            if (sp < SPLASH_END)
                p = 0;
            else
                sp = -1;
        }
        if (sp < 0 || sp >= SPLASH_OUT_AT)
            a.intro += dt;   // the picker's fade-in from black waits for the splash
        if (a.launch >= 0) {
            a.launch += dt;
            if (a.launch >= 0.85f) {
                result = 0;
                break;
            }
        } else if (dialog) {
            if (p & UI_B_CROSS) {
                result = 1;
                break;
            }
            if (p & (UI_B_CIRCLE | UI_B_OPTIONS))
                dialog = 0;
        } else {
            Game *g = g_n ? &g_games[sel] : NULL;
            if (p & UI_B_TRIANGLE) {
                char keep[256] = "";
                if (g)
                    snprintf(keep, sizeof keep, "%s", g->folder);
                scan(games_dir);
                sel = 0;
                for (int i = 0; i < g_n; i++)
                    if (!strcmp(g_games[i].folder, keep))
                        sel = i;
                a.scroll = (float)sel;
                focus = 0;
                g = g_n ? &g_games[sel] : NULL;
            }
            if (p & UI_B_CIRCLE)
                dialog = 1;
            if (g && focus == 0) {
                if ((p & UI_B_RIGHT) && sel + 1 < g_n)
                    sel++;
                if ((p & UI_B_LEFT) && sel > 0)
                    sel--;
                if ((p & UI_B_R1))
                    sel = sel + 5 < g_n ? sel + 5 : g_n - 1;
                if ((p & UI_B_L1))
                    sel = sel > 5 ? sel - 5 : 0;
                g = &g_games[sel];
                if ((p & UI_B_DOWN) && g->ok)
                    focus = 1;
            } else if (g && focus > 0) {
                if (p & UI_B_UP)
                    focus--;
                if ((p & UI_B_DOWN) && focus < 2)
                    focus++;
                int changed = 0;
                if (focus == 1) {
                    int fi = ui_fps_step_index(g->set.fps_limit);
                    if ((p & UI_B_RIGHT) && fi > 0)
                        fi--, changed = 1;
                    if ((p & UI_B_LEFT) && fi < 3)
                        fi++, changed = 1;
                    g->set.fps_limit = ui_fps_steps[fi];
                    if (changed)
                        a.value_bump[0] = 1;
                } else if (focus == 2) {
                    if ((p & UI_B_RIGHT) && !g->set.confirm_circle)
                        g->set.confirm_circle = 1, changed = 1;
                    if ((p & UI_B_LEFT) && g->set.confirm_circle)
                        g->set.confirm_circle = 0, changed = 1;
                    if (changed)
                        a.value_bump[1] = 1;
                }
                if (changed)
                    ui_game_save(g->folder, &g->set);
            }
            if (g && g->ok && (p & UI_B_CROSS)) {
                snprintf(out, (size_t)outsz, "%s", g->folder);
                ui_history_touch(g->folder);
                a.launch = 0;
                ui_music_fade(0, 0.8f);
                mvmz_log("picker: start %s", g->folder);
            }
        }
        // animation
        a.scroll = ui_approach(a.scroll, (float)sel, 14, dt);
        a.focus_y = ui_approach(a.focus_y, (float)focus, 16, dt);
        for (int r = 0; r < 3; r++)
            a.row_hl[r] = ui_approach(a.row_hl[r], focus == r ? 1.0f : 0.0f, 18, dt);
        a.dialog = ui_approach(a.dialog, dialog ? 1.0f : 0.0f, 16, dt);
        for (int k = 0; k < 2; k++)
            a.value_bump[k] = ui_approach(a.value_bump[k], 0, 12, dt);

        io->begin(io->ud, &w, &h);
        ui_begin(w, h);
        ui_clear(ui_rgba(0, 0, 0, 1));
        if (sp < 0 || sp >= SPLASH_OUT_AT)
            draw_picker(games_dir, sel, focus, &a, now - t0, 0);
        if (sp >= 0)
            draw_splash(splash_text_alpha(sp));
        ui_end();
        ui_text_cache_trim();
        if (io->present(io->ud)) {
            result = 1;
            break;
        }
    }
    for (int i = 0; i < g_n; i++)
        ui_image_free(&g_games[i].icon);
    ui_image_free(&g_logo);
    return result;
}
