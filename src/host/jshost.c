#include "host/jshost.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host/clock.h"
#include "host/fileio.h"
#include "host/log.h"

JSRuntime *mvmz_js_new_runtime(void)
{
    mvmz_clock_init();
    JS_SetDateNowFunc(mvmz_date_now_ms);
    JSRuntime *rt = JS_NewRuntime();
    if (!rt)
        return NULL;
    // The game's code runs on the main thread, whose stack the platform layer sizes (PS4: we
    // run JS on a thread with a large stack); keep QuickJS's own check generous.
    JS_SetMaxStackSize(rt, 4 * 1024 * 1024);
    return rt;
}

static JSValue js_log_impl(JSContext *ctx, int argc, JSValueConst *argv, const char *prefix)
{
    char line[4096];
    size_t pos = 0;
    line[0] = 0;
    for (int i = 0; i < argc; i++) {
        const char *s = JS_ToCString(ctx, argv[i]);
        if (!s)
            return JS_EXCEPTION;
        int n = snprintf(line + pos, sizeof line - pos, "%s%s", i ? " " : "", s);
        JS_FreeCString(ctx, s);
        if (n < 0)
            break;
        pos += (size_t)n;
        if (pos >= sizeof line - 1) {
            pos = sizeof line - 1;
            break;
        }
    }
    mvmz_log("%s%s", prefix, line);
    return JS_UNDEFINED;
}

static JSValue js_console_log(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    return js_log_impl(ctx, argc, argv, "");
}

static JSValue js_console_warn(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    return js_log_impl(ctx, argc, argv, "[warn] ");
}

static JSValue js_console_error(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    return js_log_impl(ctx, argc, argv, "[error] ");
}

JSContext *mvmz_js_new_context(JSRuntime *rt)
{
    JSContext *ctx = JS_NewContext(rt);
    if (!ctx)
        return NULL;
    JSValue global = JS_GetGlobalObject(ctx);
    JSValue console = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, console, "log", JS_NewCFunction(ctx, js_console_log, "log", 1));
    JS_SetPropertyStr(ctx, console, "info", JS_NewCFunction(ctx, js_console_log, "info", 1));
    JS_SetPropertyStr(ctx, console, "debug", JS_NewCFunction(ctx, js_console_log, "debug", 1));
    JS_SetPropertyStr(ctx, console, "warn", JS_NewCFunction(ctx, js_console_warn, "warn", 1));
    JS_SetPropertyStr(ctx, console, "error", JS_NewCFunction(ctx, js_console_error, "error", 1));
    JS_SetPropertyStr(ctx, global, "console", console);
    JS_SetPropertyStr(ctx, global, "print", JS_NewCFunction(ctx, js_console_log, "print", 1));
    JS_FreeValue(ctx, global);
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

int mvmz_js_eval(JSContext *ctx, const char *src, size_t len, const char *filename)
{
    JSValue v = JS_Eval(ctx, src, len, filename, JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(v)) {
        mvmz_js_log_exception(ctx);
        return -1;
    }
    JS_FreeValue(ctx, v);
    return 0;
}

int mvmz_js_eval_file(JSContext *ctx, const char *path)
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
