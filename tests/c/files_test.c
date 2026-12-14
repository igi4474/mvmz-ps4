// The file layer's confinement (src/net/files.c): every path a game names (XHR, NW.js fs) stays in
// the roots. A symbolic link inside a root never leads out of it (refused, whatever it points at),
// and a root whose folder name holds a backslash is refused (a backslash is a separator to the
// path rules, so "a\..\.." would otherwise widen the root).
// Prints "RESULT: all N passed".
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "net/files.h"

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
    FILE *f = fopen(path, "w");
    if (f) {
        fputs(text, f);
        fclose(f);
    }
}

int main(void)
{
    char base[] = "/tmp/mvmz-files-XXXXXX";
    if (!mkdtemp(base)) {
        printf("FAIL mkdtemp\n");
        return 1;
    }
    char game[512], out_dir[512], p[1024], q[1024], out[1024];
    snprintf(game, sizeof game, "%s/game", base);
    snprintf(out_dir, sizeof out_dir, "%s/outside", base);
    mkdir(game, 0755);
    mkdir(out_dir, 0755);
    snprintf(p, sizeof p, "%s/data", game);
    mkdir(p, 0755);
    snprintf(p, sizeof p, "%s/data/Map001.json", game);
    put(p, "{}");
    snprintf(p, sizeof p, "%s/secret.txt", out_dir);
    put(p, "secret");
    // links: a folder and a file pointing out, a folder and a file pointing inside
    snprintf(p, sizeof p, "%s/link", game);
    symlink(out_dir, p);
    snprintf(p, sizeof p, "%s/filelink.txt", game);
    snprintf(q, sizeof q, "%s/secret.txt", out_dir);
    symlink(q, p);
    snprintf(p, sizeof p, "%s/inlink", game);
    symlink("data", p);
    snprintf(p, sizeof p, "%s/dangling.txt", game);
    snprintf(q, sizeof q, "%s/new.txt", out_dir);
    symlink(q, p);

    check("root set", mvmz_files_init(game) == 0);
    check("a plain file resolves", mvmz_files_resolve("data/Map001.json", out, sizeof out) == 1);
    check("in any case", mvmz_files_resolve("Data/map001.JSON", out, sizeof out) == 1);
    check("a folder link out: refused", mvmz_files_resolve("link/secret.txt", out, sizeof out) == 0);
    check("the folder link itself: refused", mvmz_files_resolve("link", out, sizeof out) == 0);
    check("a file link out: refused", mvmz_files_resolve("filelink.txt", out, sizeof out) == 0);
    check("a link that stays inside: refused too", mvmz_files_resolve("inlink/Map001.json", out, sizeof out) == 0);
    snprintf(p, sizeof p, "%s/link/secret.txt", game);
    check("abs: through a folder link: refused", mvmz_files_resolve_abs(p, out, sizeof out) == -1);
    snprintf(p, sizeof p, "%s/link/new/deeper.txt", game);
    check("abs: a new file under a folder link: refused", mvmz_files_resolve_abs(p, out, sizeof out) == -1);
    snprintf(p, sizeof p, "%s/LINK/secret.txt", game);
    check("abs: the link in another case: refused", mvmz_files_resolve_abs(p, out, sizeof out) == -1);
    snprintf(p, sizeof p, "%s/filelink.txt", game);
    check("abs: a file link: refused", mvmz_files_resolve_abs(p, out, sizeof out) == -1);
    snprintf(p, sizeof p, "%s/dangling.txt", game);
    check("abs: a dangling link (a write would create its target): refused", mvmz_files_resolve_abs(p, out, sizeof out) == -1);
    snprintf(p, sizeof p, "%s/save/file1.rpgsave", game);
    check("abs: a new file in a new folder: allowed (missing)", mvmz_files_resolve_abs(p, out, sizeof out) == 0);
    snprintf(p, sizeof p, "%s/data/Map001.json", game);
    check("abs: a plain file", mvmz_files_resolve_abs(p, out, sizeof out) == 1);

    // backslashes in a root's own name
    char bs[512];
    snprintf(bs, sizeof bs, "%s/x\\..\\..", game);
    mkdir(bs, 0755);
    check("a root with a backslash in its name: refused", mvmz_files_init(bs) != 0);
    snprintf(bs, sizeof bs, "%s/x\\..\\../data/Map001.json", game);
    check("and nothing resolves through it", mvmz_files_resolve_abs(bs, out, sizeof out) == -1);
    check("an extra root with a backslash: refused", mvmz_files_add_root("/tmp/a\\..") != 0);

    char cmd[600];
    snprintf(cmd, sizeof cmd, "rm -rf '%s'", base);
    if (system(cmd) != 0)
        printf("note: could not remove %s\n", base);
    if (g_fail)
        printf("RESULT: %d of %d failed\n", g_fail, g_n);
    else
        printf("RESULT: all %d passed\n", g_n);
    return g_fail != 0;
}
