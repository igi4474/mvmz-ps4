// PS4 start-up check of the one allocator (docs/JSC-STUDY.md §13): memory the libc allocates for
// itself (strdup, a FILE and its buffer, getline's line, vasprintf's string) must come from
// mimalloc and go back to it through free/fclose. mi_any_heap_contains() says whether mimalloc owns
// a pointer; a second allocator would show here as "not owned", or crash in free.
//
// SPDX-License-Identifier: GPL-3.0-or-later
#define _GNU_SOURCE
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <pthread.h>
#include <mimalloc.h>
#include <mimalloc-stats.h>

#include "host/log.h"
#include "platform/ps4/ps4.h"

static int g_fail;

static void own(const char *what, const void *p)
{
    int ok = p && mi_any_heap_contains(p);
    if (!ok)
        g_fail++;
    mvmz_log("alloc-check: %-34s %s", what, !p ? "NULL" : ok ? "mimalloc" : "NOT mimalloc");
}

static char *fmt(const char *f, ...)
{
    va_list ap;
    va_start(ap, f);
    char *s = NULL;
    if (vasprintf(&s, f, ap) < 0)
        s = NULL;
    va_end(ap);
    return s;
}

// A new thread: can it allocate, from mimalloc? Also reported, not counted: whether its
// thread-locals start from their initial values. On the console they have started zeroed in some
// builds and initialised in others (docs/JSC-STUDY.md §13.1-13.2; the first malloc on a new thread
// crashed until mimalloc's per-thread pointer was made to start NULL), so either answer is normal
// here; our own thread-locals all start at 0 for that reason.
static _Thread_local volatile long g_tls_init = 0x5ca1ab1e;

static void *thread_check(void *arg)
{
    (void)arg;
    mvmz_log("alloc-check: new thread: initialised thread-local reads %#lx (%s; not counted)", (long)g_tls_init,
             g_tls_init == 0x5ca1ab1e ? "its initial value" : g_tls_init == 0 ? "zeroed, as the console does" : "NOT its initial value");
    void *p[64];
    for (int i = 0; i < 64; i++)
        p[i] = malloc((size_t)(16 << (i % 12)));
    int owned = 0;
    for (int i = 0; i < 64; i++) {
        owned += p[i] && mi_any_heap_contains(p[i]);
        free(p[i]);
    }
    mvmz_log("alloc-check: new thread: 64 malloc/free, %d by mimalloc", owned);
    return (void *)(long)(owned == 64);
}

// Returns the number of failures (0: one allocator).
int mvmz_ps4_alloc_check(const char *file)
{
    g_fail = 0;
    mvmz_log("alloc-check: mimalloc %d", mi_version());

    char *d = strdup("libc strdup");
    own("strdup", d);
    free(d);

    char *s = fmt("vasprintf %d", 42);
    own("vasprintf", s);
    free(s);

    FILE *f = fopen(file, "rb");
    if (f) {
        own("fopen: the FILE", f);
        char *line = NULL;
        size_t cap = 0;
        ssize_t n = getline(&line, &cap, f);   // libc grows the line with realloc
        own("getline: the line", line);
        free(line);
        if (fclose(f) != 0)   // frees the FILE (and its buffer) through free
            g_fail++;
        mvmz_log("alloc-check: getline read %zd bytes; fclose done", n);
    } else {
        mvmz_log("alloc-check: cannot open %s (FILE test skipped)", file);
        g_fail++;
    }

    // the entry points a library may use instead of malloc
    void *p = NULL;
    int rc = posix_memalign(&p, 4096, 100);
    own("posix_memalign 4096", p);
    if (rc || ((uintptr_t)p & 4095))
        g_fail++;
    free(p);
    p = aligned_alloc(64, 640);
    own("aligned_alloc 64", p);
    if ((uintptr_t)p & 63)
        g_fail++;
    free(p);
    p = memalign(256, 10);
    own("memalign 256", p);
    free(p);
    p = valloc(10);
    own("valloc", p);
    free(p);
    unsigned char *c = calloc(1000, 4);
    own("calloc", c);
    for (int i = 0; c && i < 4000; i++)
        if (c[i])
            g_fail++;
    c = realloc(c, 1 << 20);   // grows into a large block
    own("realloc to 1 MB", c);
    size_t us = malloc_usable_size(c);   // QuickJS's memory accounting relies on this
    if (us < (1u << 20))
        g_fail++;
    mvmz_log("alloc-check: malloc_usable_size of the 1 MB block: %zu", us);
    free(c);

    pthread_t t;
    void *ok = NULL;
    if (pthread_create(&t, NULL, thread_check, NULL) == 0 && pthread_join(t, &ok) == 0 && ok)
        ;
    else
        g_fail++;

    mvmz_log("alloc-check: %s (%d failure(s))", g_fail ? "FAILED" : "one allocator", g_fail);
    return g_fail;
}

// mimalloc's options for trials, by name: "purge_delay" etc. mimalloc reads its MIMALLOC_* variables
// before main, so a value from launch.txt or jsc-trial.txt is set here instead (from then on).
static const struct {
    const char *name;
    mi_option_t opt;
} g_mi_opts[] = {
    {"purge_delay", mi_option_purge_delay},             // ms before freed memory goes back (10; -1 never)
    {"purge_decommits", mi_option_purge_decommits},     // 1: give it back (madvise), 0: reset only
    {"arena_purge_mult", mi_option_arena_purge_mult},   // arena purge delay = purge_delay * this
    {"arena_eager_commit", mi_option_arena_eager_commit},
    {"page_commit_on_demand", mi_option_page_commit_on_demand},
    {"page_full_retain", mi_option_page_full_retain},
    {"arena_reserve", mi_option_arena_reserve},         // KiB reserved per arena
};

int mvmz_ps4_mi_option(const char *name, const char *value)
{
    for (size_t i = 0; i < sizeof g_mi_opts / sizeof g_mi_opts[0]; i++)
        if (!strcmp(name, g_mi_opts[i].name)) {
            mi_option_set(g_mi_opts[i].opt, strtol(value, NULL, 10));
            mvmz_log("mimalloc: %s = %ld", name, mi_option_get(g_mi_opts[i].opt));
            return 0;
        }
    mvmz_log("mimalloc: unknown option \"%s\"", name);
    return -1;
}

// mimalloc's own figures: what it has reserved and committed (now, peak), what the program has
// allocated, how much it has purged (given back) and with how many calls; then the same after a
// forced collection, which purges everything freed: memory that then goes away was mimalloc's
// cache, memory that stays is still in use
static void mi_line(const char *who, const char *when)
{
    mi_stats_t_decl(st);
    if (!mi_stats_get(&st)) {
        mvmz_log("mimalloc (%s, %s): no stats", who, when);
        return;
    }
    mvmz_log("mimalloc (%s, %s): committed %.1f MB now, %.1f MB peak | reserved %.1f MB, %lld arena(s) | allocated"
             " %.1f MB now, %.1f MB peak | purged %.1f MB in %lld call(s), reset %lld call(s)",
             who, when, st.committed.current / 1048576.0, st.committed.peak / 1048576.0, st.reserved.current / 1048576.0,
             (long long)st.arena_count.total, st.allocated.current / 1048576.0, st.allocated.peak / 1048576.0, st.purged.total / 1048576.0,
             (long long)st.purge_calls.total, (long long)st.reset_calls.total);
}

double mvmz_ps4_mi_allocated_mb(void)
{
    mi_stats_t_decl(st);
    return mi_stats_get(&st) ? st.allocated.current / 1048576.0 : -1;
}

void mvmz_ps4_mi_report(const char *who)
{
    mi_line(who, "as is");
    mi_collect(true);
    mi_line(who, "after mi_collect(true)");
}
