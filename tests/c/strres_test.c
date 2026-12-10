// Tests for the string-array resolver (src/js/strres.c) on small synthetic scripts of the
// obfuscator.io shape. Prints "RESULT: all N passed" on success.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "js/strres.h"
#include "quickjs.h"

static int g_pass, g_fail;
static void check(const char *name, int ok)
{
    printf("%s %s\n", ok ? "ok" : "FAIL", name);
    if (ok)
        g_pass++;
    else
        g_fail++;
}

// array function, decoder (offset 0x10), rotation (until 'name' is first) and the code using it
#define ARR "function _0x1a2b(){const _0x3c4d=['value','abc','name'];_0x1a2b=function(){return _0x3c4d;};return _0x1a2b();}"
#define DEC(n) "function " n "(_0x4a,_0x5b){const _0x6c=_0x1a2b();return " n "=function(_0x7d,_0x8e){_0x7d=_0x7d-0x10;let _0x9f=_0x6c[_0x7d];return _0x9f;}," n "(_0x4a,_0x5b);}"
#define ROT(first) "(function(_0x5e6f,_0x7a8b){const _0x9c0d=_0x5e6f();while(!![]){if(_0x9c0d[0x0]==='" first "'&&_0x7a8b===0x1)break;else _0x9c0d['push'](_0x9c0d['shift']());}}(_0x1a2b,0x1));"
#define USE "const _0xab=_0x2f3e;var o={};o[_0xab(0x10)]=1;o[_0xab(0x11)]='x';function f(){const _0xcd=_0xab;return o[_0xcd(0x10)]+_0xcd(0x12);}var R=f();"

static char *resolve(const char *src, MvmzStrresInfo *si)
{
    size_t olen = 0;
    return mvmz_strres_resolve(src, strlen(src), &olen, si);
}

static char *run_r(const char *src)   // evaluates src, returns String(R)
{
    JSRuntime *rt = JS_NewRuntime();
    JSContext *ctx = JS_NewContext(rt);
    char *res = NULL;
    JSValue v = JS_Eval(ctx, src, strlen(src), "<t>", JS_EVAL_TYPE_GLOBAL);
    if (!JS_IsException(v)) {
        JSValue g = JS_GetGlobalObject(ctx), r = JS_GetPropertyStr(ctx, g, "R");
        const char *s = JS_ToCString(ctx, r);
        res = s ? strdup(s) : NULL;
        JS_FreeCString(ctx, s);
        JS_FreeValue(ctx, r);
        JS_FreeValue(ctx, g);
    }
    JS_FreeValue(ctx, v);
    JS_FreeContext(ctx);
    JS_FreeRuntime(rt);
    return res;
}

int main(void)
{
    MvmzStrresInfo si;
    {
        const char *src = ARR DEC("_0x2f3e") ROT("name") USE;
        char *out = resolve(src, &si);
        check("resolves the pattern", out && si.resolved == 4 && !strcmp(si.decoder, "_0x2f3e") && si.aliases == 3);
        check("calls become literals", out && strstr(out, "o[\"name\"]=1") && strstr(out, "o[\"value\"]") &&
                                            strstr(out, "+\"abc\";"));
        check("rotation loop kept", out && strstr(out, ROT("name")));
        char *a = run_r(src), *b = out ? run_r(out) : NULL;
        check("same result as the original", a && b && !strcmp(a, "1abc") && !strcmp(a, b));
        free(a);
        free(b);
        free(out);
    }
    {
        const char *src = ARR DEC("_0x2f3e") DEC("_0x3f4e") ROT("name") USE;
        char *out = resolve(src, &si);
        check("two decoders: original kept", !out && si.found && strstr(si.why, "more than one"));
    }
    {
        const char *src = ARR DEC("_0x2f3e") ROT("name") USE "var Z=_0xab(0x20);";
        char *out = resolve(src, &si);
        check("a decode that is not a string: original kept", !out && si.found && strstr(si.why, "decode of 0x20"));
    }
    {
        const char *src = ARR DEC("_0x2f3e") ROT("zzz") USE;
        char *out = resolve(src, &si);
        check("rotation that never ends: time limit, original kept", !out && si.found && strstr(si.why, "did not run"));
    }
    {
        const char *src = ARR DEC("_0x2f3e") USE;
        char *out = resolve(src, &si);
        check("no rotation call: original kept", !out && si.found && strstr(si.why, "rotation"));
    }
    {
        const char *src = "var o={};o.name=1;function f(){return o.name+'abc';}var R=f();";
        char *out = resolve(src, &si);
        check("plain script: not found", !out && !si.found);
    }
    {
        const char *src = ARR DEC("_0x2f3e") ROT("name") USE "var s=x._0xab(0x10);";
        char *out = resolve(src, &si);
        check("member call with an alias name left alone", out && strstr(out, "x._0xab(0x10)"));
        free(out);
    }
    printf("RESULT: %s\n", g_fail ? "FAIL" : "");
    if (!g_fail)
        printf("RESULT: all %d passed\n", g_pass);
    return g_fail != 0;
}
