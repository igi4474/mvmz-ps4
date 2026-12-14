// Settings and launch.txt parsing (review finding 12): a mistyped engine name is not taken for
// "auto", an overlong line is skipped whole (its tail is never read as another line), and a save
// that cannot be written leaves the old file as it was.
// Prints "RESULT: all N passed".
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "host/fileio.h"
#include "ui/settings.h"

static int g_n, g_fail;
static void check(const char *name, int ok)
{
    g_n++;
    if (!ok)
        g_fail++;
    printf("%s %s\n", ok ? "ok" : "FAIL", name);
}

static void put(const char *path, const char *text)
{
    FILE *f = fopen(path, "wb");
    if (f) {
        fputs(text, f);
        fclose(f);
    }
}

int main(void)
{
    char dir[] = "/tmp/mvmz-settings-XXXXXX";
    if (!mkdtemp(dir)) {
        printf("FAIL mkdtemp\n");
        return 1;
    }
    char path[600];

    check("engine names", ui_engine_from_key("auto") == UI_ENGINE_AUTO && ui_engine_from_key("quickjs") == UI_ENGINE_QUICKJS &&
                              ui_engine_from_key("jsc") == UI_ENGINE_JSC);
    check("a mistyped engine name is unknown, not auto", ui_engine_from_key("jsx") < 0 && ui_engine_from_key("") < 0);

    // an overlong line: reported, skipped whole; the next line reads as itself
    snprintf(path, sizeof path, "%s/lines.txt", dir);
    {
        char text[1200];
        memset(text, 'x', 300);
        snprintf(text + 300, sizeof text - 300, "jit-bench\nshots\r\nlast");
        put(path, text);
        FILE *f = fopen(path, "rb");
        char line[256];
        int r1 = mvmz_read_line(f, line, sizeof line);
        check("an overlong line is reported", r1 == 1 && line[0] == 0);
        int r2 = mvmz_read_line(f, line, sizeof line);
        check("... and its tail is not read as a line", r2 == 0 && !strcmp(line, "shots"));
        int r3 = mvmz_read_line(f, line, sizeof line);
        check("a last line without a newline", r3 == 0 && !strcmp(line, "last"));
        check("then the end", mvmz_read_line(f, line, sizeof line) == -1);
        fclose(f);
    }

    ui_settings_root(dir);
    snprintf(path, sizeof path, "%s/settings.ini", dir);
    put(path, "volume=40\nengine=jsx\n");
    UiGlobal g;
    ui_global_load(&g);
    check("settings.ini with a mistyped engine: the default stays", g.volume == 40 && g.engine == UI_ENGINE_AUTO);
    {
        // the value of a line too long for the reader is not taken from its tail: a comment whose
        // first 599 bytes fill a 600-byte line buffer, then "volume=5"
        char text[1500];
        int n = snprintf(text, sizeof text, "volume=70\nmusic=1\n#");
        memset(text + n, 'y', 598);
        snprintf(text + n + 598, sizeof text - n - 598, "volume=5\n");
        put(path, text);
        ui_global_load(&g);
        check("settings.ini: an overlong line is skipped whole", g.volume == 70);
    }

    // a save that fails (the temporary file is on a full disk): the old file stays
    put(path, "volume=33\nscreen=0\nfps_counter=0\nmusic=1\nengine=quickjs\n");
    char tmp[620];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    if (symlink("/dev/full", tmp) != 0) {
        printf("FAIL symlink\n");
        return 1;
    }
    ui_global_load(&g);
    g.volume = 90;
    ui_global_save(&g);
    size_t len = 0;
    uint8_t *now = mvmz_read_file(path, &len);
    check("a failed save leaves the old settings.ini", now && strstr((char *)now, "volume=33") && !strstr((char *)now, "volume=90"));
    free(now);
    unlink(tmp);
    ui_global_save(&g);
    now = mvmz_read_file(path, &len);
    check("a save that can be written is", now && strstr((char *)now, "volume=90"));
    free(now);

    char cmd[600];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", dir);
    if (system(cmd)) {
    }
    if (g_fail)
        printf("RESULT: FAIL (%d of %d)\n", g_fail, g_n);
    else
        printf("RESULT: all %d passed\n", g_n);
    return g_fail != 0;
}
