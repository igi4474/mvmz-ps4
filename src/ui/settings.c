// Launcher settings (see settings.h). Plain key=value files; unknown keys are kept out (rewritten).
#include "ui/settings.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#include "host/fileio.h"
#include "host/log.h"

static char g_root[512] = "/data/mvmz-ps4";

const int ui_fps_steps[4] = {60, 30, 20, 15};

int ui_fps_step_index(int fps)
{
    for (int i = 0; i < 4; i++)
        if (ui_fps_steps[i] == fps)
            return i;
    return 0;
}

void ui_settings_root(const char *dir)
{
    snprintf(g_root, sizeof g_root, "%s", dir);
}

// file name for a game folder: anything outside [A-Za-z0-9._ -] becomes '_'
static void game_file(const char *folder, char *out, size_t sz)
{
    char safe[256];
    size_t i = 0;
    for (; folder[i] && i < sizeof safe - 1; i++) {
        char c = folder[i];
        int ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '.' ||
                 c == '_' || c == '-' || c == ' ';
        safe[i] = ok ? c : '_';
    }
    safe[i] = 0;
    if (!strcmp(safe, ".") || !strcmp(safe, ".."))
        safe[0] = '_';
    snprintf(out, sz, "%s/settings/%s.ini", g_root, safe);
}

// calls fn(key, value) for each key=value line
static void read_kv(const char *path, void (*fn)(void *ud, const char *k, const char *v), void *ud)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return;
    char line[600];
    for (int r; (r = mvmz_read_line(f, line, sizeof line)) >= 0;) {
        if (r)
            mvmz_log("settings: a line over %d bytes in %s skipped", (int)sizeof line - 1, path);
        char *eq = strchr(line, '=');
        if (!eq || line[0] == '#' || line[0] == ';')
            continue;
        *eq = 0;
        char *k = line, *v = eq + 1;
        while (*k == ' ')
            k++;
        for (char *e = k + strlen(k); e > k && e[-1] == ' ';)
            *--e = 0;
        while (*v == ' ')
            v++;
        fn(ud, k, v);
    }
    fclose(f);
}

static int clampi(int v, int lo, int hi)
{
    return v < lo ? lo : v > hi ? hi : v;
}

const char *const ui_engine_keys[UI_ENGINE_N] = {"auto", "quickjs", "jsc"};

int ui_engine_from_key(const char *v)
{
    for (int i = 0; i < UI_ENGINE_N; i++)
        if (!strcmp(v, ui_engine_keys[i]))
            return i;
    return -1;
}

// a settings file's engine value: an unknown name keeps what is there (and says so)
static void engine_kv(int *engine, const char *v)
{
    int e = ui_engine_from_key(v);
    if (e < 0)
        mvmz_log("settings: unknown engine \"%s\" ignored (auto, quickjs or jsc)", v);
    else
        *engine = e;
}

static void global_kv(void *ud, const char *k, const char *v)
{
    UiGlobal *g = ud;
    if (!strcmp(k, "volume"))
        g->volume = clampi(atoi(v), 0, 100);
    else if (!strcmp(k, "screen"))
        g->screen = clampi(atoi(v), 0, UI_SCREEN_N - 1);
    else if (!strcmp(k, "fps_counter"))
        g->fps_corner = clampi(atoi(v), 0, UI_FPS_N - 1);
    else if (!strcmp(k, "music"))
        g->music = atoi(v) != 0;
    else if (!strcmp(k, "engine"))
        engine_kv(&g->engine, v);
}

void ui_global_load(UiGlobal *g)
{
    g->volume = 100;
    g->screen = UI_SCREEN_FIT_SMOOTH;
    g->fps_corner = UI_FPS_OFF;
    g->music = 1;
    g->engine = UI_ENGINE_AUTO;
    char path[600];
    snprintf(path, sizeof path, "%s/settings.ini", g_root);
    read_kv(path, global_kv, g);
}

// Through a temporary file, which replaces the file only once it is all on disk: a full disk or a
// failed write leaves the old file as it was.
static void write_file(const char *path, const char *text)
{
    char tmp[620];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "wb");
    if (!f) {
        mvmz_log("settings: cannot write %s", path);
        return;
    }
    int ok = fputs(text, f) >= 0;
    ok = fflush(f) == 0 && ok;
    ok = fsync(fileno(f)) == 0 && ok;
    ok = fclose(f) == 0 && ok;
    if (!ok) {
        remove(tmp);
        mvmz_log("settings: cannot write %s (disk full?): the old file is kept", path);
        return;
    }
    if (rename(tmp, path) != 0) {
        remove(path);
        rename(tmp, path);
    }
}

void ui_global_save(const UiGlobal *g)
{
    char path[600], text[256];
    snprintf(path, sizeof path, "%s/settings.ini", g_root);
    snprintf(text, sizeof text, "volume=%d\nscreen=%d\nfps_counter=%d\nmusic=%d\nengine=%s\n", g->volume, g->screen,
             g->fps_corner, g->music, ui_engine_keys[g->engine]);
    write_file(path, text);
}

static void game_kv(void *ud, const char *k, const char *v)
{
    UiGame *s = ud;
    if (!strcmp(k, "fps_limit"))
        s->fps_limit = ui_fps_steps[ui_fps_step_index(atoi(v))];
    else if (!strcmp(k, "confirm"))
        s->confirm_circle = !strcmp(v, "circle");
    else if (!strcmp(k, "when_behind"))
        s->slow_down = !strcmp(v, "slow_down");
    else if (!strcmp(k, "engine"))
        engine_kv(&s->engine, v);
    else if (!strcmp(k, "string_resolver"))
        s->strres = strcmp(v, "off") != 0;
}

void ui_game_load(const char *folder, UiGame *s)
{
    s->fps_limit = 60;
    s->confirm_circle = 0;
    s->slow_down = 0;
    s->engine = UI_ENGINE_AUTO;
    s->strres = 1;
    char path[600];
    game_file(folder, path, sizeof path);
    read_kv(path, game_kv, s);
}

void ui_game_save(const char *folder, const UiGame *s)
{
    char dir[600], path[600], text[192];
    snprintf(dir, sizeof dir, "%s/settings", g_root);
    mvmz_mkdir_p(dir);
    game_file(folder, path, sizeof path);
    snprintf(text, sizeof text, "fps_limit=%d\nconfirm=%s\nwhen_behind=%s\nengine=%s\nstring_resolver=%s\n", s->fps_limit,
             s->confirm_circle ? "circle" : "cross", s->slow_down ? "slow_down" : "catch_up", ui_engine_keys[s->engine],
             s->strres ? "on" : "off");
    write_file(path, text);
}

// history.txt: "<unix time>\t<folder>" per line
typedef struct {
    const char *folder;
    long long t;
} HistFind;

static void hist_read(void (*fn)(void *ud, long long t, const char *folder), void *ud)
{
    char path[600];
    snprintf(path, sizeof path, "%s/history.txt", g_root);
    FILE *f = fopen(path, "rb");
    if (!f)
        return;
    char line[600];
    for (int r; (r = mvmz_read_line(f, line, sizeof line)) >= 0;) {
        char *tab = strchr(line, '\t');
        if (!tab)
            continue;
        *tab = 0;
        fn(ud, atoll(line), tab + 1);
    }
    fclose(f);
}

static void hist_find(void *ud, long long t, const char *folder)
{
    HistFind *h = ud;
    if (!strcmp(folder, h->folder))
        h->t = t;
}

long long ui_history_get(const char *folder)
{
    HistFind h = {folder, 0};
    hist_read(hist_find, &h);
    return h.t;
}

typedef struct {
    char *text;
    size_t len, cap;
    const char *skip;
} HistOut;

static void hist_copy(void *ud, long long t, const char *folder)
{
    HistOut *o = ud;
    if (!strcmp(folder, o->skip))
        return;
    size_t need = strlen(folder) + 32;
    if (o->len + need >= o->cap) {
        o->cap = (o->cap + need) * 2;
        o->text = realloc(o->text, o->cap);
    }
    o->len += (size_t)snprintf(o->text + o->len, o->cap - o->len, "%lld\t%s\n", t, folder);
}

void ui_history_touch(const char *folder)
{
    HistOut o = {NULL, 0, 0, folder};
    o.cap = 4096;
    o.text = malloc(o.cap);
    if (!o.text)
        return;
    o.text[0] = 0;
    hist_read(hist_copy, &o);
    size_t need = strlen(folder) + 32;
    if (o.len + need >= o.cap)
        o.text = realloc(o.text, o.cap = o.len + need + 1);
    snprintf(o.text + o.len, o.cap - o.len, "%lld\t%s\n", (long long)time(NULL), folder);
    char path[600];
    snprintf(path, sizeof path, "%s/history.txt", g_root);
    write_file(path, o.text);
    free(o.text);
}
