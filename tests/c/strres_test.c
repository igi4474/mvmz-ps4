// Tests for the string-array resolver (src/js/strres.c) on small synthetic scripts of the
// obfuscator.io shape. Prints "RESULT: all N passed" on success.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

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
    // only code is rewritten, and only names that are the decoder everywhere (review finding 15)
    {
        // a call written inside strings, a template's text, a comment and after a regex with a quote:
        // the text stays as written; the template's ${} is code and resolves
        const char *src = ARR DEC("_0x2f3e") ROT("name") USE
            "var re=/'/g;var S1='_0xab(0x10)',S2=\"_0xab(0x11)\",S3=`_0xab(0x12)${_0xab(0x10)}`;"
            "/* _0xab(0x11) */ // _0xab(0x12)\n"
            "var S4='it\\'s _0xab(0x10)';R=[S1,S2,S3,S4,re.source].join('|');";
        char *out = resolve(src, &si);
        char *a = run_r(src), *b = out ? run_r(out) : NULL;
        check("calls inside strings, templates and comments are not rewritten", out && a && b && !strcmp(a, b));
        check("... but a template's ${} code is", out && strstr(out, "${\"name\"}"));
        check("... and the code around them still is", out && strstr(out, "o[\"name\"]=1"));
        free(a);
        free(b);
        free(out);
    }
    {
        // a parameter with the alias's name: in g, _0xab is not the decoder
        const char *src = ARR DEC("_0x2f3e") ROT("name") USE
            "function g(_0xab){return _0xab(0x10);}R=g(function(n){return 'p'+n;});";
        char *out = resolve(src, &si);
        char *a = run_r(src), *b = out ? run_r(out) : NULL;
        check("a parameter named like an alias: original kept", !out && si.found && strstr(si.why, "otherwise"));
        check("... and the original's result is the right one", a && !strcmp(a, "p16"));
        free(a);
        free(b);
        free(out);
    }
    {
        // an alias assigned something else later
        const char *src = ARR DEC("_0x2f3e") ROT("name") USE
            "_0xab=function(n){return 'r'+n;};R=_0xab(0x10);";
        char *out = resolve(src, &si);
        check("an alias reassigned: original kept", !out && si.found && strstr(si.why, "otherwise"));
        free(out);
    }
    {
        // a string that never ends: the script cannot be read safely
        const char *src = ARR DEC("_0x2f3e") ROT("name") USE "var s='abc";
        char *out = resolve(src, &si);
        check("an unterminated string: original kept", !out && si.found);
        free(out);
    }
    // limits (review finding 4): what one script can make the resolver do is bounded
    {
        // a decoder that returns 1 MB strings: a literal that long is refused
        const char *src = ARR "function _0x2f3e(_0x4a,_0x5b){const _0x6c=_0x1a2b();return _0x2f3e=function(_0x7d,_0x8e){return 'a'.repeat(0x100000);},_0x2f3e(_0x4a,_0x5b);}" ROT("name") USE;
        char *out = resolve(src, &si);
        check("a decoded string over 64 KB: original kept", !out && si.found && strstr(si.why, "too long"));
        free(out);
    }
    {
        // 32 KB strings (allowed) at 600 call sites: 19 MB from a 9 KB script is refused
        size_t cap = 64 * 1024, n = 0;
        char *src = malloc(cap);
        n += (size_t)snprintf(src + n, cap - n, "%s", ARR "function _0x2f3e(_0x4a,_0x5b){const _0x6c=_0x1a2b();return _0x2f3e=function(_0x7d,_0x8e){return 'a'.repeat(0x8000);},_0x2f3e(_0x4a,_0x5b);}" ROT("name") "var R=[");
        for (int i = 0; i < 600; i++)
            n += (size_t)snprintf(src + n, cap - n, "_0x2f3e(0x10),");
        snprintf(src + n, cap - n, "];");
        char *out = resolve(src, &si);
        check("a result far larger than the script: original kept", !out && si.found && strstr(si.why, "too large"));
        free(out);
        free(src);
    }
    {
        // 8000 aliases, each defined before the one it copies, so each pass over 1 MB finds one more:
        // the time limit holds (3 s) in the C loops too, not just in the sandbox
        size_t cap = 2 * 1024 * 1024, n = 0;
        char *src = malloc(cap);
        n += (size_t)snprintf(src + n, cap - n, "%s", ARR DEC("_0x2f3e") ROT("name"));
        for (int i = 8000; i > 0; i--) {
            if (i == 1)
                n += (size_t)snprintf(src + n, cap - n, "var _0xa%04x=_0x2f3e;", i);
            else
                n += (size_t)snprintf(src + n, cap - n, "var _0xa%04x=_0xa%04x;", i, i - 1);
        }
        n += (size_t)snprintf(src + n, cap - n, "/*");
        memset(src + n, ' ', 1000000);
        n += 1000000;
        snprintf(src + n, cap - n, "*/var R=_0xa1f40(0x10);");
        struct timespec t0, t1;
        clock_gettime(CLOCK_MONOTONIC, &t0);
        char *out = resolve(src, &si);
        clock_gettime(CLOCK_MONOTONIC, &t1);
        double ms = (double)(t1.tv_sec - t0.tv_sec) * 1000 + (double)(t1.tv_nsec - t0.tv_nsec) / 1e6;
        printf("alias chain: %.0f ms, %s\n", ms, out ? "resolved" : si.why);
        check("a long alias chain stops at the time limit", ms < 4500 && (out || strstr(si.why, "time")));
        free(out);
        free(src);
    }
    if (g_fail)
        printf("RESULT: FAIL (%d of %d)\n", g_fail, g_fail + g_pass);
    else
        printf("RESULT: all %d passed\n", g_pass);
    return g_fail != 0;
}
