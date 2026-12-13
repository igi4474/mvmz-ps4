#include "host/jshost.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host/clock.h"
#include "host/fileio.h"
#include "host/log.h"

static mjs_val js_log_impl(mjs_ctx *ctx, int argc, mjs_val *argv, const char *prefix)
{
    char line[4096];
    size_t pos = 0;
    line[0] = 0;
    for (int i = 0; i < argc; i++) {
        const char *s = mjs_to_cstring(ctx, argv[i]);
        if (!s)
            return MJS_EXCEPTION;
        int n = snprintf(line + pos, sizeof line - pos, "%s%s", i ? " " : "", s);
        mjs_free_cstring(ctx, s);
        if (n < 0)
            break;
        pos += (size_t)n;
        if (pos >= sizeof line - 1) {
            pos = sizeof line - 1;
            break;
        }
    }
    mvmz_log("%s%s", prefix, line);
    return MJS_UNDEFINED;
}

MJS_FN(js_console_log)
{
    (void)this_val;
    return js_log_impl(ctx, argc, argv, "");
}

MJS_FN(js_console_warn)
{
    (void)this_val;
    return js_log_impl(ctx, argc, argv, "[warn] ");
}

MJS_FN(js_console_error)
{
    (void)this_val;
    return js_log_impl(ctx, argc, argv, "[error] ");
}

static void install_console(mjs_ctx *ctx)
{
    mjs_val global = mjs_get_global(ctx);
    mjs_val console = mjs_new_object(ctx);
    mjs_set_property_str(ctx, console, "log", mjs_new_function(ctx, js_console_log, "log", 1));
    mjs_set_property_str(ctx, console, "info", mjs_new_function(ctx, js_console_log, "info", 1));
    mjs_set_property_str(ctx, console, "debug", mjs_new_function(ctx, js_console_log, "debug", 1));
    mjs_set_property_str(ctx, console, "warn", mjs_new_function(ctx, js_console_warn, "warn", 1));
    mjs_set_property_str(ctx, console, "error", mjs_new_function(ctx, js_console_error, "error", 1));
    mjs_set_property_str(ctx, global, "console", console);
    mjs_set_property_str(ctx, global, "print", mjs_new_function(ctx, js_console_log, "print", 1));
    mjs_free(ctx, global);
}

mjs_ctx *mvmz_js_new_engine(void)
{
    mvmz_clock_init();
    mjs_set_date_now(mvmz_date_now_ms);
    mjs_ctx *ctx = mjs_new_engine();
    if (ctx)
        install_console(ctx);
    return ctx;
}

void mvmz_js_log_exception(mjs_ctx *ctx)
{
    mjs_val ex = mjs_get_exception(ctx);
    const char *msg = mjs_to_cstring(ctx, ex);
    const char *stack = NULL;
    mjs_val st = MJS_UNDEFINED;
    if (mjs_is_error(ctx, ex)) {
        st = mjs_get_property_str(ctx, ex, "stack");
        if (!mjs_is_undefined(st))
            stack = mjs_to_cstring(ctx, st);
    }
    mvmz_log("[js exception] %s%s%s", msg ? msg : "?", stack ? "\n" : "", stack ? stack : "");
    if (stack)
        mjs_free_cstring(ctx, stack);
    if (msg)
        mjs_free_cstring(ctx, msg);
    mjs_free(ctx, st);
    mjs_free(ctx, ex);
}

int mvmz_js_eval(mjs_ctx *ctx, const char *src, size_t len, const char *filename)
{
    if (mjs_eval_script(ctx, src, len, filename, NULL) != 0) {
        mvmz_js_log_exception(ctx);
        return -1;
    }
    return 0;
}

int mvmz_js_eval_file(mjs_ctx *ctx, const char *path)
{
    size_t len;
    uint8_t *buf = mvmz_read_file(path, &len);
    if (!buf) {
        mvmz_log("cannot read %s", path);
        return -1;
    }
    int r = mvmz_js_eval(ctx, (const char *)buf, len, path);
    free(buf);
    return r;
}

#ifndef MVMZ_JS_JSC
// ---- QuickJS only (spike tools)
JSRuntime *mvmz_js_new_runtime(void)
{
    mvmz_clock_init();
    JS_SetDateNowFunc(mvmz_date_now_ms);
    JSRuntime *rt = JS_NewRuntime();
    if (!rt)
        return NULL;
    JS_SetMaxStackSize(rt, 4 * 1024 * 1024);
    return rt;
}

JSContext *mvmz_js_new_context(JSRuntime *rt)
{
    JSContext *ctx = JS_NewContext(rt);
    if (ctx)
        install_console(ctx);
    return ctx;
}

int mvmz_js_run_jobs(JSRuntime *rt)
{
    int n = 0;
    for (;;) {
        JSContext *jctx;
        int r = JS_ExecutePendingJob(rt, &jctx);
        if (r == 0)
            return n;
        if (r < 0) {
            mvmz_js_log_exception(jctx);
            return -1;
        }
        n++;
    }
}
#endif
