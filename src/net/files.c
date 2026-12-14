#include "net/files.h"

#include <ctype.h>
#include <dirent.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#define MAX_ROOTS 4
#define PATH_MAX_ 1024

static char g_roots[MAX_ROOTS][PATH_MAX_];
static int g_nroots;

// ------------------------------------------------------------------ listing cache
// One entry per folder whose listing was needed (an exact lookup failed in it): its real path and
// its names. Folders are few (a game has tens), so a small open hash is plenty.
typedef struct {
    char *dir;       // real path, NULL = empty slot
    char **names;    // real names
    int n;
} Listing;

#define LCAP 512
static Listing g_list[LCAP];

static uint32_t hash_str(const char *s)
{
    uint32_t h = 2166136261u;
    for (; *s; s++)
        h = (h ^ (uint8_t)*s) * 16777619u;
    return h;
}

static void listing_free(Listing *l)
{
    for (int i = 0; i < l->n; i++)
        free(l->names[i]);
    free(l->names);
    free(l->dir);
    memset(l, 0, sizeof *l);
}

void mvmz_files_invalidate(const char *real_dir)
{
    if (!real_dir) {
        for (int i = 0; i < LCAP; i++)
            if (g_list[i].dir)
                listing_free(&g_list[i]);
        return;
    }
    // removing from an open hash: rebuild the probe chain after the removed slot
    uint32_t i = hash_str(real_dir) % LCAP;
    for (int k = 0; k < LCAP && g_list[i].dir; k++, i = (i + 1) % LCAP) {
        if (!strcmp(g_list[i].dir, real_dir)) {
            listing_free(&g_list[i]);
            for (uint32_t j = (i + 1) % LCAP; g_list[j].dir; j = (j + 1) % LCAP) {
                Listing moved = g_list[j];
                memset(&g_list[j], 0, sizeof g_list[j]);
                uint32_t h = hash_str(moved.dir) % LCAP;
                while (g_list[h].dir)
                    h = (h + 1) % LCAP;
                g_list[h] = moved;
            }
            return;
        }
    }
}

static const Listing *listing_get(const char *dir)
{
    uint32_t i = hash_str(dir) % LCAP;
    int k = 0;
    for (; k < LCAP && g_list[i].dir; k++, i = (i + 1) % LCAP)
        if (!strcmp(g_list[i].dir, dir))
            return &g_list[i];
    if (k >= LCAP - 1) {   // full (pathological): start over
        mvmz_files_invalidate(NULL);
        i = hash_str(dir) % LCAP;
    }
    DIR *d = opendir(dir);
    if (!d)
        return NULL;
    Listing l = {strdup(dir), NULL, 0};
    int cap = 0;
    struct dirent *de;
    while ((de = readdir(d))) {
        if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
            continue;
        if (l.n == cap) {
            cap = cap ? cap * 2 : 32;
            l.names = realloc(l.names, sizeof(char *) * (size_t)cap);
        }
        l.names[l.n++] = strdup(de->d_name);
    }
    closedir(d);
    g_list[i] = l;
    return &g_list[i];
}

// ------------------------------------------------------------------ paths
static int kind_of(const char *p)
{
    struct stat st;
    if (stat(p, &st) != 0)
        return 0;
    return S_ISDIR(st.st_mode) ? 2 : 1;
}

int mvmz_files_init(const char *game_root)
{
    mvmz_files_invalidate(NULL);
    g_nroots = 0;
    return mvmz_files_add_root(game_root);
}

const char *mvmz_files_root(void)
{
    return g_nroots ? g_roots[0] : "";
}

// Normalises an absolute path in place: backslashes to '/', no "//", ".", "..". Returns 0, or -1
// if ".." goes above "/".
static int normalise(char *p)
{
    for (char *c = p; *c; c++)
        if (*c == '\\')
            *c = '/';
    char *out = p, *in = p;
    if (*in != '/')
        return -1;
    while (*in) {
        while (*in == '/')
            in++;
        if (!*in)
            break;
        char *e = strchr(in, '/');
        size_t len = e ? (size_t)(e - in) : strlen(in);
        if (len == 1 && in[0] == '.') {
        } else if (len == 2 && in[0] == '.' && in[1] == '.') {
            if (out == p)
                return -1;
            while (out > p && out[-1] != '/')
                out--;
            out--;   // the '/' before the removed component
            if (out < p)
                out = p;
        } else {
            *out++ = '/';
            memmove(out, in, len);
            out += len;
        }
        in += len;
    }
    if (out == p)
        *out++ = '/';
    *out = 0;
    return 0;
}

int mvmz_files_add_root(const char *abs_root)
{
    // a backslash is a separator to normalise(): "games/a\..\.." would widen the root
    if (g_nroots >= MAX_ROOTS || !abs_root || strchr(abs_root, '\\'))
        return -1;
    char *r = g_roots[g_nroots];
    snprintf(r, PATH_MAX_, "%s", abs_root);
    if (normalise(r) != 0)
        return -1;
    size_t n = strlen(r);
    if (n > 1 && r[n - 1] == '/')
        r[n - 1] = 0;
    g_nroots++;
    return 0;
}

static int inside_root(const char *norm)
{
    for (int i = 0; i < g_nroots; i++) {
        size_t n = strlen(g_roots[i]);
        if (!strncmp(norm, g_roots[i], n) && (norm[n] == 0 || norm[n] == '/'))
            return 1;
    }
    return 0;
}

// -1 if a component of path below its first rlen characters (the root) is a symbolic link, even
// one pointing inside: games ship none, and a link could lead anywhere (or be made to). Components
// that do not exist end the walk (nothing below them exists either).
static int has_link(const char *path, size_t rlen)
{
    char cur[PATH_MAX_];
    size_t n = strlen(path);
    if (n >= sizeof cur)
        return -1;
    memcpy(cur, path, n + 1);
    for (size_t i = rlen + 1; i <= n; i++) {
        if (path[i] != '/' && path[i] != 0)
            continue;
        cur[i] = 0;
        struct stat st;
        int r = lstat(cur, &st);
        cur[i] = path[i];
        if (r != 0)
            return 0;
        if (S_ISLNK(st.st_mode))
            return -1;
    }
    return 0;
}

// Real-case lookup of norm (normalised, absolute) starting from the root it lies in: exact match
// first, else component by component. Missing components are copied as given. Returns the kind,
// or -1 if the path goes through a symbolic link.
static int lookup(const char *norm, char *out, size_t outsz)
{
    const char *root = NULL;
    size_t rlen = 0;
    for (int i = 0; i < g_nroots; i++) {
        size_t n = strlen(g_roots[i]);
        if (!strncmp(norm, g_roots[i], n) && (norm[n] == 0 || norm[n] == '/') && n > rlen) {
            root = g_roots[i];
            rlen = n;
        }
    }
    if (!root)
        return 0;
    if ((size_t)snprintf(out, outsz, "%s", norm) >= outsz)
        return 0;
    if (has_link(out, rlen))
        return -1;
    int k = kind_of(out);
    if (k)
        return k;
    char cur[PATH_MAX_];
    snprintf(cur, sizeof cur, "%s", root);
    const char *p = norm + rlen;
    int missing = 0;
    while (*p) {
        while (*p == '/')
            p++;
        if (!*p)
            break;
        const char *e = strchr(p, '/');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        char comp[256];
        if (len >= sizeof comp)
            return 0;
        memcpy(comp, p, len);
        comp[len] = 0;
        const char *real = comp;
        if (!missing) {
            const Listing *l = listing_get(cur);
            const char *hit = NULL;
            for (int i = 0; l && i < l->n; i++) {
                if (!strcmp(l->names[i], comp)) {
                    hit = l->names[i];
                    break;
                }
                if (!hit && !strcasecmp(l->names[i], comp))
                    hit = l->names[i];
            }
            if (hit)
                real = hit;
            else
                missing = 1;
        }
        size_t cl = strlen(cur);
        if ((size_t)snprintf(cur + cl, sizeof cur - cl, "/%s", real) >= sizeof cur - cl)
            return 0;
        p += len;
    }
    snprintf(out, outsz, "%s", cur);
    if (has_link(out, rlen))
        return -1;
    return missing ? 0 : kind_of(out);
}

int mvmz_files_resolve(const char *rel, char *out, size_t outsz)
{
    if (!g_nroots || !rel)
        return 0;
    char p[PATH_MAX_];
    if ((size_t)snprintf(p, sizeof p, "%s/%s", g_roots[0], rel) >= sizeof p)
        return 0;
    if (normalise(p) != 0 || !inside_root(p))
        return 0;
    int k = lookup(p, out, outsz);
    return k < 0 ? 0 : k;
}

int mvmz_files_resolve_abs(const char *abs, char *out, size_t outsz)
{
    char p[PATH_MAX_];
    if (!abs || (size_t)snprintf(p, sizeof p, "%s", abs) >= sizeof p)
        return -1;
    // Windows-style "C:/..." never names a game file here
    if (normalise(p) != 0 || !inside_root(p))
        return -1;
    return lookup(p, out, outsz);
}
