// JSC trial, milestone 2 (docs/JSC-STUDY.md §14): the cost of one native call, QuickJS against
// JavaScriptCore's C API. The same JS calls WebGL-shaped natives that decode their arguments the
// way src/webgl/webgl.c does, without the GL call itself (the GL cost is the same on both engines):
//   nop()                          no arguments, returns undefined
//   uniform4f(loc, x, y, z, w)     a wrapped object's private pointer + 4 numbers
//   drawElements(mode, n, type, o) 4 numbers
//   bufferSubData(t, off, f32)     2 numbers + a typed array's bytes
//   bindTexture(t, tex)            1 number + keeps a reference to the object (WebGL's binding
//                                  shadows: QuickJS dup/free, JSC protect/unprotect)
//   createTexture()                a new wrapped object with a private pointer and a finalizer
// Each is timed over N calls after a warm-up (JSC's JIT tiers up), minus an empty loop; best of 3.
// JSC three ways: its C API as documented; the same callbacks through a C++ trampoline that keeps
// the lock (jsc_fastcall.cpp); and that plus numbers and undefined decoded inline (a JSValueRef is
// the encoded value on 64-bit, APICast.h), with no API call for them.
//
// SPDX-License-Identifier: GPL-3.0-or-later
#include <JavaScriptCore/JavaScript.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "quickjs.h"

#include "host/clock.h"
#include "host/log.h"

typedef struct {
    uint32_t name;
} Obj;

static volatile double g_sink;   // the natives' results go here, so nothing is optimised away

static const char k_js[] =
    "(function () {\n"
    "  var tex = createTexture(), loc = createTexture(), f32 = new Float32Array(16);\n"
    "  var cases = {\n"
    "    empty: function (n) { for (var i = 0; i < n; i++) {} },\n"
    "    nop: function (n) { for (var i = 0; i < n; i++) nop(); },\n"
    "    uniform4f: function (n) { for (var i = 0; i < n; i++) uniform4f(loc, 1.5, 2.5, i, 4.5); },\n"
    "    drawElements: function (n) { for (var i = 0; i < n; i++) drawElements(4, 6, 5123, i); },\n"
    "    bufferSubData: function (n) { for (var i = 0; i < n; i++) bufferSubData(34962, 0, f32); },\n"
    "    bindTexture: function (n) { for (var i = 0; i < n; i++) bindTexture(3553, (i & 1) ? tex : loc); },\n"
    "    createTexture: function (n) { for (var i = 0; i < n; i++) createTexture(); }\n"
    "  };\n"
    "  var out = {}, N = 200000;\n"
    "  for (var k in cases) {\n"
    "    cases[k](N);\n"   // warm-up
    "    var best = 1e9;\n"
    "    for (var r = 0; r < 3; r++) { var t0 = now(); cases[k](N); var t = now() - t0; if (t < best) best = t; }\n"
    "    out[k] = best * 1e6 / N;\n"   // ns per iteration
    "  }\n"
    "  var s = '';\n"
    "  for (var k in out) if (k != 'empty') s += k + ' ' + (out[k] - out.empty).toFixed(1) + ' ';\n"
    "  return s + '(empty loop ' + out.empty.toFixed(1) + ' ns per iteration)';\n"
    "})()";

// ------------------------------------------------------------------ QuickJS
static JSClassID g_q_class;
static JSValue g_q_slot = JS_NULL;

static void q_finalizer(JSRuntime *rt, JSValue v)
{
    (void)rt;
    free(JS_GetOpaque(v, g_q_class));
}

static double q_num(JSContext *ctx, JSValueConst v)   // as webgl.c's F()
{
    if (JS_VALUE_GET_TAG(v) == JS_TAG_INT)
        return JS_VALUE_GET_INT(v);
    double r = 0;
    if (JS_ToFloat64(ctx, &r, v))
        JS_FreeValue(ctx, JS_GetException(ctx));
    return r;
}

static JSValue q_now(JSContext *ctx, JSValueConst t, int argc, JSValueConst *argv)
{
    (void)t, (void)argc, (void)argv;
    return JS_NewFloat64(ctx, mvmz_mono_ms());
}
static JSValue q_nop(JSContext *ctx, JSValueConst t, int argc, JSValueConst *argv)
{
    (void)ctx, (void)t, (void)argc, (void)argv;
    return JS_UNDEFINED;
}
static JSValue q_uniform4f(JSContext *ctx, JSValueConst t, int argc, JSValueConst *argv)
{
    (void)t, (void)argc;
    Obj *o = JS_GetOpaque(argv[0], g_q_class);
    g_sink = (o ? o->name : 0) + q_num(ctx, argv[1]) + q_num(ctx, argv[2]) + q_num(ctx, argv[3]) + q_num(ctx, argv[4]);
    return JS_UNDEFINED;
}
static JSValue q_draw(JSContext *ctx, JSValueConst t, int argc, JSValueConst *argv)
{
    (void)t, (void)argc;
    g_sink = q_num(ctx, argv[0]) + q_num(ctx, argv[1]) + q_num(ctx, argv[2]) + q_num(ctx, argv[3]);
    return JS_UNDEFINED;
}
static JSValue q_bufsub(JSContext *ctx, JSValueConst t, int argc, JSValueConst *argv)
{
    (void)t, (void)argc;
    size_t off = 0, n = 0, bpe = 0, total = 0;
    JSValue buf = JS_GetTypedArrayBuffer(ctx, argv[2], &off, &n, &bpe);   // as webgl.c's get_bytes()
    uint8_t *p = JS_GetArrayBuffer(ctx, &total, buf);
    JS_FreeValue(ctx, buf);
    g_sink = q_num(ctx, argv[0]) + q_num(ctx, argv[1]) + (p ? p[off] : 0) + (double)n;
    return JS_UNDEFINED;
}
static JSValue q_bind(JSContext *ctx, JSValueConst t, int argc, JSValueConst *argv)
{
    (void)t, (void)argc;
    JSValue old = g_q_slot;   // as webgl.c's set_shadow()
    g_q_slot = JS_IsObject(argv[1]) ? JS_DupValue(ctx, argv[1]) : JS_NULL;
    JS_FreeValue(ctx, old);
    g_sink = q_num(ctx, argv[0]);
    return JS_UNDEFINED;
}
static JSValue q_create(JSContext *ctx, JSValueConst t, int argc, JSValueConst *argv)
{
    (void)t, (void)argc, (void)argv;
    Obj *o = calloc(1, sizeof *o);
    JSValue v = JS_NewObjectClass(ctx, (int)g_q_class);
    JS_SetOpaque(v, o);
    return v;
}

static void callbench_qjs(void)
{
    JSRuntime *rt = JS_NewRuntime();
    JSContext *ctx = JS_NewContext(rt);
    JS_NewClassID(rt, &g_q_class);
    JSClassDef def = {"WebGLObject", .finalizer = q_finalizer};
    JS_NewClass(rt, g_q_class, &def);
    JSValue g = JS_GetGlobalObject(ctx);
    struct {
        const char *name;
        JSCFunction *fn;
        int len;
    } fns[] = {{"now", q_now, 0},          {"nop", q_nop, 0},           {"uniform4f", q_uniform4f, 5},
               {"drawElements", q_draw, 4}, {"bufferSubData", q_bufsub, 3}, {"bindTexture", q_bind, 2},
               {"createTexture", q_create, 0}};
    for (size_t i = 0; i < sizeof fns / sizeof fns[0]; i++)
        JS_SetPropertyStr(ctx, g, fns[i].name, JS_NewCFunction(ctx, fns[i].fn, fns[i].name, fns[i].len));
    JS_FreeValue(ctx, g);
    JSValue r = JS_Eval(ctx, k_js, sizeof k_js - 1, "callbench.js", JS_EVAL_TYPE_GLOBAL);
    const char *s = JS_IsException(r) ? NULL : JS_ToCString(ctx, r);
    mvmz_log("callbench QuickJS, ns per call: %s", s ? s : "(exception)");
    if (s)
        JS_FreeCString(ctx, s);
    JS_FreeValue(ctx, r);
    JS_FreeValue(ctx, g_q_slot);
    g_q_slot = JS_NULL;
    JS_FreeContext(ctx);
    JS_FreeRuntime(rt);
}

// ------------------------------------------------------------------ JavaScriptCore
static JSClassRef g_j_class;
static JSValueRef g_j_slot;

static void j_finalize(JSObjectRef o)
{
    free(JSObjectGetPrivate(o));
}

#define JFN(name) \
    static JSValueRef name(JSContextRef ctx, JSObjectRef f, JSObjectRef t, size_t argc, const JSValueRef argv[], JSValueRef *exc)
#define JUNUSED (void)f, (void)t, (void)argc, (void)exc

JFN(j_now)
{
    JUNUSED, (void)argv;
    return JSValueMakeNumber(ctx, mvmz_mono_ms());
}
JFN(j_nop)
{
    JUNUSED, (void)argv;
    return JSValueMakeUndefined(ctx);
}
JFN(j_uniform4f)
{
    JUNUSED;
    Obj *o = JSValueIsObjectOfClass(ctx, argv[0], g_j_class) ? JSObjectGetPrivate((JSObjectRef)argv[0]) : NULL;
    g_sink = (o ? o->name : 0) + JSValueToNumber(ctx, argv[1], NULL) + JSValueToNumber(ctx, argv[2], NULL) +
             JSValueToNumber(ctx, argv[3], NULL) + JSValueToNumber(ctx, argv[4], NULL);
    return JSValueMakeUndefined(ctx);
}
JFN(j_draw)
{
    JUNUSED;
    g_sink = JSValueToNumber(ctx, argv[0], NULL) + JSValueToNumber(ctx, argv[1], NULL) +
             JSValueToNumber(ctx, argv[2], NULL) + JSValueToNumber(ctx, argv[3], NULL);
    return JSValueMakeUndefined(ctx);
}
JFN(j_bufsub)
{
    JUNUSED;
    uint8_t *p = NULL;
    size_t n = 0;
    if (JSValueIsObject(ctx, argv[2])) {
        JSObjectRef a = (JSObjectRef)argv[2];
        p = JSObjectGetTypedArrayBytesPtr(ctx, a, NULL);
        n = JSObjectGetTypedArrayByteLength(ctx, a, NULL);
    }
    g_sink = JSValueToNumber(ctx, argv[0], NULL) + JSValueToNumber(ctx, argv[1], NULL) + (p ? p[0] : 0) + (double)n;
    return JSValueMakeUndefined(ctx);
}
JFN(j_bind)
{
    JUNUSED;
    JSValueRef old = g_j_slot;
    g_j_slot = JSValueIsObject(ctx, argv[1]) ? argv[1] : NULL;
    if (g_j_slot)
        JSValueProtect(ctx, g_j_slot);
    if (old)
        JSValueUnprotect(ctx, old);
    g_sink = JSValueToNumber(ctx, argv[0], NULL);
    return JSValueMakeUndefined(ctx);
}
JFN(j_create)
{
    JUNUSED, (void)argv;
    return JSObjectMake(ctx, g_j_class, calloc(1, sizeof(Obj)));
}

// --- inline values: JSC's 64-bit encoding (JSCJSValue.h), checked against the API at start
#define J_NUMBER_TAG 0xfffe000000000000ull
#define J_DOUBLE_OFFSET (1ull << 49)
#define J_NOT_CELL (J_NUMBER_TAG | 2ull)
#define J_UNDEFINED ((JSValueRef)(uintptr_t)0xa)

static inline double jnum(JSContextRef ctx, JSValueRef v)
{
    uint64_t b = (uint64_t)(uintptr_t)v;
    if ((b & J_NUMBER_TAG) == J_NUMBER_TAG)
        return (int32_t)(uint32_t)b;
    if (b & J_NUMBER_TAG) {
        b -= J_DOUBLE_OFFSET;
        double d;
        memcpy(&d, &b, sizeof d);
        return d;
    }
    return JSValueToNumber(ctx, v, NULL);
}
static inline void *jpriv(JSValueRef v)   // a cell's private pointer (NULL if not one of ours)
{
    uint64_t b = (uint64_t)(uintptr_t)v;
    return b && !(b & J_NOT_CELL) ? JSObjectGetPrivate((JSObjectRef)v) : NULL;
}

JFN(i_nop)
{
    JUNUSED, (void)argv, (void)ctx;
    return J_UNDEFINED;
}
JFN(i_uniform4f)
{
    JUNUSED;
    Obj *o = jpriv(argv[0]);
    g_sink = (o ? o->name : 0) + jnum(ctx, argv[1]) + jnum(ctx, argv[2]) + jnum(ctx, argv[3]) + jnum(ctx, argv[4]);
    return J_UNDEFINED;
}
JFN(i_draw)
{
    JUNUSED;
    g_sink = jnum(ctx, argv[0]) + jnum(ctx, argv[1]) + jnum(ctx, argv[2]) + jnum(ctx, argv[3]);
    return J_UNDEFINED;
}
JFN(i_bufsub)
{
    JUNUSED;
    uint8_t *p = NULL;
    size_t n = 0;
    if (jpriv(argv[2]) == NULL && JSValueIsObject(ctx, argv[2])) {
        p = JSObjectGetTypedArrayBytesPtr(ctx, (JSObjectRef)argv[2], NULL);
        n = JSObjectGetTypedArrayByteLength(ctx, (JSObjectRef)argv[2], NULL);
    }
    g_sink = jnum(ctx, argv[0]) + jnum(ctx, argv[1]) + (p ? p[0] : 0) + (double)n;
    return J_UNDEFINED;
}

typedef JSValueRef (*jcb)(JSContextRef, JSObjectRef, JSObjectRef, size_t, const JSValueRef[], JSValueRef *);
JSObjectRef mvmz_jsc_fast_function(JSContextRef ctx, const char *name, unsigned length, jcb fn);   // jsc_fastcall.cpp

// the inline encoding agrees with the API? (else the inline variant is skipped)
static int inline_ok(JSContextRef ctx)
{
    double d = 2.75;
    return JSValueMakeUndefined(ctx) == J_UNDEFINED && jnum(ctx, JSValueMakeNumber(ctx, 7)) == 7 &&
           jnum(ctx, JSValueMakeNumber(ctx, d)) == d && jnum(ctx, JSValueMakeNumber(ctx, -1e300)) == -1e300;
}

static void callbench_jsc_mode(int mode)   // 0: C API, 1: C++ trampoline, 2: trampoline + inline values
{
    JSClassDefinition def = kJSClassDefinitionEmpty;
    def.className = "WebGLObject";
    def.finalize = j_finalize;
    g_j_class = JSClassCreate(&def);
    JSGlobalContextRef ctx = JSGlobalContextCreate(NULL);
    JSObjectRef g = JSContextGetGlobalObject(ctx);
    struct {
        const char *name;
        JSObjectCallAsFunctionCallback fn;
        JSObjectCallAsFunctionCallback fast;
        unsigned len;
    } fns[] = {{"now", j_now, j_now, 0},
               {"nop", j_nop, i_nop, 0},
               {"uniform4f", j_uniform4f, i_uniform4f, 5},
               {"drawElements", j_draw, i_draw, 4},
               {"bufferSubData", j_bufsub, i_bufsub, 3},
               {"bindTexture", j_bind, j_bind, 2},
               {"createTexture", j_create, j_create, 0}};
    static const char *k_mode[] = {"C API", "C++ trampoline", "trampoline + inline values"};
    if (mode == 2 && !inline_ok(ctx)) {
        mvmz_log("callbench JSC (%s): the inline encoding does not match this JSC; skipped", k_mode[mode]);
        JSGlobalContextRelease(ctx);
        JSClassRelease(g_j_class);
        return;
    }
    for (size_t i = 0; i < sizeof fns / sizeof fns[0]; i++) {
        JSStringRef s = JSStringCreateWithUTF8CString(fns[i].name);
        JSObjectRef f = mode == 0 ? JSObjectMakeFunctionWithCallback(ctx, s, fns[i].fn)
                                  : mvmz_jsc_fast_function(ctx, fns[i].name, fns[i].len, mode == 2 ? fns[i].fast : fns[i].fn);
        JSObjectSetProperty(ctx, g, s, f, kJSPropertyAttributeNone, NULL);
        JSStringRelease(s);
    }
    JSStringRef src = JSStringCreateWithUTF8CString(k_js);
    JSValueRef exc = NULL;
    JSValueRef r = JSEvaluateScript(ctx, src, NULL, NULL, 1, &exc);
    JSStringRelease(src);
    char buf[512] = "(exception)";
    if (r && !exc) {
        JSStringRef rs = JSValueToStringCopy(ctx, r, NULL);
        JSStringGetUTF8CString(rs, buf, sizeof buf);
        JSStringRelease(rs);
    }
    mvmz_log("callbench JSC (%s), ns per call: %s", k_mode[mode], buf);
    if (g_j_slot)
        JSValueUnprotect(ctx, g_j_slot);
    g_j_slot = NULL;
    JSGlobalContextRelease(ctx);
    JSClassRelease(g_j_class);
}

void callbench_run(void)
{
    callbench_qjs();
    for (int mode = 0; mode < 3; mode++)
        callbench_jsc_mode(mode);
}
