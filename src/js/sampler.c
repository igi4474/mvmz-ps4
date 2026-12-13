// Sampling profiler for the runtime and the headless runs (MVMZ_SAMPLE=<interval ms>).
//
// Build with -DMVMZ_QJS_PROFILE=ON for unbiased numbers: QuickJS normally polls the interrupt
// handler only every 10000 calls/backward jumps, so samples land where calls are frequent rather
// than where time goes; that build polls on every one. A high-resolution timer (POSIX timer on
// CLOCK_MONOTONIC; setitimer is tick-bound, 4 ms) marks when a sample is due and the next poll
// takes it. The headless run is single-threaded and CPU-bound, so wall time is CPU time.
//
// QuickJS has no sampling profiler, and profile.js (wrapping every method) cannot say which plugin
// a cost belongs to: plugins replace methods inside closures. Here the interpreter's interrupt
// handler (polled on calls and backward jumps) takes a sample when the interval has passed: it
// constructs an Error, whose stack names every JS frame with its script file, and charges the
// time since the previous sample to that stack:
//   - self: the file (and function) of the innermost JS frame; native frames (builtins) are
//     charged to the JS code that called them;
//   - inclusive: every distinct file on the stack (once per sample).
// Files are reported by base name, so each plugin is one row. Time spent outside JS polls (long
// native calls) lands on the stack that was current when the poll came. The profiler's own cost
// is excluded from the weights but not from the frame times, so compare shares, not sums.
#include "sampler.h"

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifndef MVMZ_PS4
#include <time.h>
#define SAMPLER_TIMER 1
static timer_t g_timer;
#endif

#include "host/clock.h"
#include "host/log.h"

#define MAX_FILES 512
#define FN_SLOTS 16384
#define MAX_DEPTH 256

typedef struct {
    char name[96];
    double self, incl;
    unsigned seen;            // sample id of the last inclusive charge
} FileRec;

typedef struct {
    char *key;                // "file\tfunction"
    double self;
    char where[32];           // one "line:col" seen, to find the function
} FnRec;

static JSContext *g_ctx;
static JSValue g_error_ctor = JS_UNDEFINED;
static double g_interval = 0.5;
static int g_installed, g_active, g_in_handler;
static double g_last, g_active_ms, g_active_t0, g_sampled_ms;
static unsigned g_samples;
static volatile sig_atomic_t g_due;
#ifdef SAMPLER_TIMER
static void on_sigprof(int sig)
{
    (void)sig;
    g_due = 1;
}
#endif
static FileRec g_files[MAX_FILES];
static int g_nfiles;
static FnRec g_fns[FN_SLOTS];
static int g_nfns;
static int g_by_pos;          // MVMZ_SAMPLE_POS: one function row per sampled position (line:col)

static FileRec *file_rec(const char *name, size_t len)
{
    if (len >= sizeof g_files[0].name)
        len = sizeof g_files[0].name - 1;
    for (int i = 0; i < g_nfiles; i++)
        if (strlen(g_files[i].name) == len && !memcmp(g_files[i].name, name, len))
            return &g_files[i];
    if (g_nfiles == MAX_FILES)
        return &g_files[MAX_FILES - 1];
    FileRec *f = &g_files[g_nfiles++];
    memset(f, 0, sizeof *f);
    memcpy(f->name, name, len);
    f->name[len] = 0;
    return f;
}

static FnRec *fn_rec(const char *file, size_t flen, const char *fn, size_t fnlen)
{
    char key[256];
    snprintf(key, sizeof key, "%.*s\t%.*s", (int)flen, file, (int)fnlen, fn);
    uint32_t h = 2166136261u;
    for (const char *p = key; *p; p++)
        h = (h ^ (uint8_t)*p) * 16777619u;
    for (uint32_t i = 0; i < FN_SLOTS; i++) {
        FnRec *r = &g_fns[(h + i) & (FN_SLOTS - 1)];
        if (!r->key) {
            if (g_nfns > FN_SLOTS * 3 / 4)
                return NULL;
            r->key = strdup(key);
            g_nfns++;
            return r;
        }
        if (!strcmp(r->key, key))
            return r;
    }
    return NULL;
}

// One stack line: "    at NAME (FILE:LINE:COL)", "    at NAME (native)" or "    at FILE:LINE:COL".
// Sets file (base name) and function; returns 0 for native frames and unparsable lines.
static int parse_frame(const char *line, size_t len, const char **file, size_t *flen,
                       const char **fn, size_t *fnlen, const char **pos, size_t *poslen)
{
    const char *p = line, *end = line + len;
    while (p < end && *p == ' ')
        p++;
    if (end - p < 3 || memcmp(p, "at ", 3))
        return 0;
    p += 3;
    const char *loc = p, *locend = end;
    *fn = "<top>";
    *fnlen = 5;
    if (locend > p && locend[-1] == ')') {
        const char *open = memchr(p, '(', (size_t)(end - p));
        // the last " (" opens the location (function names have no parentheses in QuickJS stacks)
        for (const char *q = end - 1; q > p; q--)
            if (*q == '(' && q[-1] == ' ') {
                open = q;
                break;
            }
        if (!open)
            return 0;
        *fn = p;
        *fnlen = (size_t)(open - 1 - p);
        loc = open + 1;
        locend = end - 1;
    }
    if (locend - loc == 6 && !memcmp(loc, "native", 6))
        return 0;
    // FILE:LINE:COL -> strip two ":numbers" from the end
    const char *c = locend;
    for (int k = 0; k < 2; k++) {
        const char *q = c - 1;
        while (q > loc && *q >= '0' && *q <= '9')
            q--;
        if (q > loc && *q == ':' && q < c - 1)
            c = q;
        else
            break;
    }
    *pos = c < locend ? c + 1 : c;
    *poslen = (size_t)(locend - *pos);
    const char *base = c;
    while (base > loc && base[-1] != '/' && base[-1] != '\\')
        base--;
    *file = base;
    *flen = (size_t)(c - base);
    return *flen > 0;
}

static void charge(const char *stack, double w)
{
    g_samples++;
    g_sampled_ms += w;
    int self_done = 0;
    const char *line = stack;
    while (*line) {
        const char *nl = strchr(line, '\n');
        size_t len = nl ? (size_t)(nl - line) : strlen(line);
        const char *file, *fn, *pos;
        size_t flen, fnlen, poslen;
        if (parse_frame(line, len, &file, &flen, &fn, &fnlen, &pos, &poslen)) {
            FileRec *f = file_rec(file, flen);
            if (f->seen != g_samples) {
                f->seen = g_samples;
                f->incl += w;
            }
            if (!self_done) {
                self_done = 1;
                f->self += w;
                FnRec *r = g_by_pos ? fn_rec(file, flen, pos, poslen) : fn_rec(file, flen, fn, fnlen);
                if (r) {
                    if (!r->where[0])
                        snprintf(r->where, sizeof r->where, "%.*s", (int)poslen, pos);
                    r->self += w;
                }
            }
        }
        if (!nl)
            break;
        line = nl + 1;
    }
    if (!self_done) {
        FileRec *f = file_rec("(no JS frame)", 13);
        f->self += w;
        f->incl += w;
    }
}

#ifdef MVMZ_QJS_BELLARD
static int interrupt_handler(JSRuntime *rt, void *opaque)   // Bellard: the runtime
#else
static int interrupt_handler(JSContext *rt, void *opaque)   // quickjs-ng: the context
#endif
{
    (void)rt;
    (void)opaque;
    if (!g_active || g_in_handler)
        return 0;
#ifdef SAMPLER_TIMER
    if (!g_due)
        return 0;
    g_due = 0;
    double now = mvmz_mono_ms();
#else
    double now = mvmz_mono_ms();
    if (now - g_last < g_interval)
        return 0;
#endif
    g_in_handler = 1;
    double w = now - g_last;
    JSValue e = JS_CallConstructor(g_ctx, g_error_ctor, 0, NULL);
    if (JS_IsException(e)) {
        JS_FreeValue(g_ctx, JS_GetException(g_ctx));
    } else {
        JSValue st = JS_GetPropertyStr(g_ctx, e, "stack");
        const char *s = JS_IsString(st) ? JS_ToCString(g_ctx, st) : NULL;
        if (s) {
            charge(s, w);
            JS_FreeCString(g_ctx, s);
        }
        JS_FreeValue(g_ctx, st);
        JS_FreeValue(g_ctx, e);
    }
    g_last = mvmz_mono_ms();   // the sample's own cost is not charged to the next one
    g_in_handler = 0;
    return 0;
}

int sampler_install(JSContext *ctx)
{
    JSRuntime *rt = JS_GetRuntime(ctx);
    const char *env = getenv("MVMZ_SAMPLE");
    if (!env)
        return 0;
    double iv = atof(env);
    g_interval = iv > 0 ? iv : 0.5;
    g_by_pos = getenv("MVMZ_SAMPLE_POS") != NULL;
    g_ctx = ctx;
    JSValue global = JS_GetGlobalObject(ctx);
    g_error_ctor = JS_GetPropertyStr(ctx, global, "Error");
    // deep stacks for the inclusive column (quickjs-ng keeps 10 frames by default)
    JS_SetPropertyStr(ctx, g_error_ctor, "stackTraceLimit", JS_NewInt32(ctx, MAX_DEPTH));
    JS_FreeValue(ctx, global);
    JS_SetInterruptHandler(rt, interrupt_handler, NULL);
#ifdef SAMPLER_TIMER
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_handler = on_sigprof;
    sa.sa_flags = SA_RESTART;
    sigaction(SIGPROF, &sa, NULL);
    struct sigevent sev;
    memset(&sev, 0, sizeof sev);
    sev.sigev_notify = SIGEV_SIGNAL;
    sev.sigev_signo = SIGPROF;
    timer_create(CLOCK_MONOTONIC, &sev, &g_timer);
    long ns = (long)(g_interval * 1e6);
    struct itimerspec its = {{ns / 1000000000L, ns % 1000000000L}, {ns / 1000000000L, ns % 1000000000L}};
    timer_settime(g_timer, 0, &its, NULL);
#endif
    g_installed = 1;
    mvmz_log("sampler: on, every %.2f ms", g_interval);
    return 1;
}

void sampler_begin(void)
{
    if (!g_installed)
        return;
    g_active = 1;
    g_due = 0;
    g_last = g_active_t0 = mvmz_mono_ms();
}

void sampler_end(void)
{
    if (!g_installed)
        return;
    g_active = 0;
    g_active_ms += mvmz_mono_ms() - g_active_t0;
}

static int cmp_file(const void *a, const void *b)
{
    double x = ((const FileRec *)a)->self, y = ((const FileRec *)b)->self;
    return x < y ? 1 : x > y ? -1 : 0;
}

static int cmp_fn(const void *a, const void *b)
{
    const FnRec *x = *(FnRec *const *)a, *y = *(FnRec *const *)b;
    return x->self < y->self ? 1 : x->self > y->self ? -1 : 0;
}

static void reset(void)
{
    for (int i = 0; i < FN_SLOTS; i++) {
        free(g_fns[i].key);
        g_fns[i].key = NULL;
        g_fns[i].self = 0;
        g_fns[i].where[0] = 0;
    }
    g_nfns = 0;
    g_nfiles = 0;
    g_samples = 0;
    g_sampled_ms = 0;
    g_active_ms = 0;
}

void sampler_report(const char *phase, int frames)
{
    if (!g_installed)
        return;
    if (g_samples > 0 && frames > 0) {
        double fr = frames;
        mvmz_log("SAMPLE %-12s frames %d, samples %u, sampled %.2f of %.2f ms/frame measured", phase, frames,
                 g_samples, g_sampled_ms / fr, g_active_ms / fr);
        mvmz_log("SAMPLE %-12s %-44s %9s %6s %9s", phase, "file", "self ms/f", "self%", "incl ms/f");
        qsort(g_files, (size_t)g_nfiles, sizeof g_files[0], cmp_file);
        for (int i = 0; i < g_nfiles; i++) {
            const FileRec *f = &g_files[i];
            if (f->self / g_sampled_ms < 0.002 && f->incl / g_sampled_ms < 0.02)
                continue;
            mvmz_log("SAMPLE %-12s %-44s %9.3f %5.1f%% %9.3f", phase, f->name, f->self / fr,
                     100.0 * f->self / g_sampled_ms, f->incl / fr);
        }
        FnRec *list[FN_SLOTS];
        int n = 0;
        for (int i = 0; i < FN_SLOTS; i++)
            if (g_fns[i].key)
                list[n++] = &g_fns[i];
        qsort(list, (size_t)n, sizeof list[0], cmp_fn);
        for (int i = 0; i < n && i < (g_by_pos ? 400 : 30); i++) {
            char file[128], fn[128];
            const char *tab = strchr(list[i]->key, '\t');
            snprintf(file, sizeof file, "%.*s", (int)(tab - list[i]->key), list[i]->key);
            snprintf(fn, sizeof fn, "%s", tab + 1);
            mvmz_log("SAMPLEFN %-10s %7.3f ms/f %5.1f%%  %-40s %s (%s)", phase, list[i]->self / fr,
                     100.0 * list[i]->self / g_sampled_ms, fn, file, list[i]->where);
        }
    }
    reset();
}

void sampler_uninstall(void)
{
    if (!g_installed)
        return;
    JS_SetInterruptHandler(JS_GetRuntime(g_ctx), NULL, NULL);
#ifdef SAMPLER_TIMER
    timer_delete(g_timer);
    signal(SIGPROF, SIG_DFL);
#endif
    JS_FreeValue(g_ctx, g_error_ctor);
    g_error_ctor = JS_UNDEFINED;
    reset();
    g_installed = g_active = 0;
    g_ctx = NULL;
}
