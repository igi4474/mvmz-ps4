// Phase 1 spike: Octane benchmarks under QuickJS, same program on PC and PS4.
//   jsbench <octane dir> [benchmark ...]      (default: the classic V8 suite + Box2D)
// Prints one line per benchmark (Octane score, higher is better, and wall time) and the
// geometric mean. Each benchmark gets a fresh context, like Octane's own runner.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host/clock.h"
#include "host/jshost.h"
#include "host/log.h"
#include "spike/jsbench.h"

static const char *const DEFAULT_SET[] = {
    "richards", "deltablue", "crypto", "raytrace", "earley-boyer", "regexp", "splay",
    "navier-stokes", "box2d", NULL};

static const char *const *files_for(const char *name)
{
    static const char *one[2];
    static const char *const gb[] = {"gbemu-part1.js", "gbemu-part2.js", NULL};
    static const char *const ts[] = {"typescript-input.js", "typescript-compiler.js", "typescript.js", NULL};
    static const char *const zl[] = {"zlib-data.js", "zlib.js", NULL};
    if (!strcmp(name, "gbemu")) return gb;
    if (!strcmp(name, "typescript")) return ts;
    if (!strcmp(name, "zlib")) return zl;
    static char buf[128];
    snprintf(buf, sizeof buf, "%s.js", name);
    one[0] = buf;
    one[1] = NULL;
    return one;
}

static double g_score;
static int g_have_score;

static JSValue js_perf_now(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    return JS_NewFloat64(ctx, mvmz_mono_ms());
}

static JSValue js_report_score(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    double s = 0;
    if (argc > 0 && JS_ToFloat64(ctx, &s, argv[0]) == 0) {
        g_score = s;
        g_have_score = 1;
    }
    return JS_UNDEFINED;
}

static const char RUNNER[] =
    "BenchmarkSuite.RunSuites({\n"
    "  NotifyResult: function (name, result) { print('  ' + name + ': ' + result); },\n"
    "  NotifyError: function (name, error) { print('  ' + name + ': ERROR ' + error + (error && error.stack ? '\\n' + error.stack : '')); },\n"
    "  NotifyScore: function (score) { __reportScore(Number(score)); }\n"
    "});\n";

int jsbench_run(const char *dir, int nnames, const char *const *names)
{
    const char *const *list = nnames > 0 ? names : DEFAULT_SET;
    int count = 0, failed = 0;
    double logsum = 0, total_ms = 0;
    mvmz_log("jsbench: QuickJS-ng %s, octane dir %s", JS_GetVersion(), dir);
    for (int i = 0; nnames > 0 ? i < nnames : list[i] != NULL; i++) {
        const char *name = list[i];
        JSRuntime *rt = mvmz_js_new_runtime();
        JSContext *ctx = mvmz_js_new_context(rt);
        JSValue global = JS_GetGlobalObject(ctx);
        JSValue perf = JS_NewObject(ctx);
        JS_SetPropertyStr(ctx, perf, "now", JS_NewCFunction(ctx, js_perf_now, "now", 0));
        JS_SetPropertyStr(ctx, global, "performance", perf);
        JS_SetPropertyStr(ctx, global, "__reportScore", JS_NewCFunction(ctx, js_report_score, "__reportScore", 1));
        JS_FreeValue(ctx, global);

        char path[1024];
        int ok = 1;
        snprintf(path, sizeof path, "%s/base.js", dir);
        if (mvmz_js_eval_file(ctx, path) != 0)
            ok = 0;
        for (const char *const *f = files_for(name); ok && *f; f++) {
            snprintf(path, sizeof path, "%s/%s", dir, *f);
            if (mvmz_js_eval_file(ctx, path) != 0)
                ok = 0;
        }
        g_have_score = 0;
        double t0 = mvmz_mono_ms();
        if (ok && mvmz_js_eval(ctx, RUNNER, sizeof RUNNER - 1, "<runner>") != 0)
            ok = 0;
        if (ok)
            mvmz_js_run_jobs(rt);
        double ms = mvmz_mono_ms() - t0;
        if (ok && g_have_score && g_score > 0) {
            mvmz_log("jsbench: %-14s score %8.1f  (%.0f ms)", name, g_score, ms);
            logsum += log(g_score);
            total_ms += ms;
            count++;
        } else {
            mvmz_log("jsbench: %-14s FAILED", name);
            failed++;
        }
        JS_FreeContext(ctx);
        JS_FreeRuntime(rt);
    }
    if (count)
        mvmz_log("jsbench: geometric mean %.1f over %d benchmarks (%d failed), %.1f s",
                 exp(logsum / count), count, failed, total_ms / 1000.0);
    return failed ? 1 : 0;
}

#ifndef MVMZ_SPIKE_LIB
int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: %s <octane dir> [benchmark ...]\n", argv[0]);
        return 2;
    }
    return jsbench_run(argv[1], argc - 2, (const char *const *)argv + 2);
}
#endif
