// The JS engine layer on QuickJS (src/js/mvmz_js.h): the parts that are not inline.
//
// SPDX-License-Identifier: GPL-3.0-or-later
#include <stdlib.h>

#include "js/mvmz_js.h"

// ------------------------------------------------------------------ typed arrays
int mjs_get_bytes(mjs_ctx *ctx, mjs_val v, uint8_t **p, size_t *len)
{
    size_t n;
    uint8_t *ab = JS_GetArrayBuffer(ctx, &n, v);
    if (ab) {
        *p = ab;
        *len = n;
        return 0;
    }
    JS_FreeValue(ctx, JS_GetException(ctx));
    size_t off = 0, bpe = 0;
    JSValue buf = JS_GetTypedArrayBuffer(ctx, v, &off, &n, &bpe);
    if (JS_IsException(buf)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        return -1;
    }
    size_t total;
    ab = JS_GetArrayBuffer(ctx, &total, buf);
    JS_FreeValue(ctx, buf);   // the view keeps the buffer alive
    if (!ab)
        return -1;
    *p = ab + off;
    *len = n;
    return 0;
}

int mjs_get_bytes_kept(mjs_ctx *ctx, mjs_val v, uint8_t **p, size_t *len)
{
    return mjs_get_bytes(ctx, v, p, len);   // QuickJS typed arrays never move their bytes
}

mjs_val mjs_new_typed_array_copy(mjs_ctx *ctx, int type, const void *data, size_t bytes)
{
    JSValue ab = JS_NewArrayBufferCopy(ctx, data, bytes);
    if (JS_IsException(ab))
        return ab;
    JSValue r = JS_NewTypedArray(ctx, 1, &ab, (JSTypedArrayEnum)type);
    JS_FreeValue(ctx, ab);
    return r;
}

static void *free_buf(JSRuntime *rt, void *opaque, void *ptr, size_t size)
{
    (void)rt, (void)opaque;
    if (!size) {
        free(ptr);
        return NULL;
    }
    return realloc(ptr, size);
}

mjs_val mjs_new_array_buffer_malloced(mjs_ctx *ctx, void *data, size_t len)
{
    return JS_NewArrayBuffer(ctx, data, len, 0, free_buf, NULL, false);
}

// js_malloc'd (counted by QuickJS's collector), freed through the runtime
static void *js_buf(JSRuntime *rt, void *opaque, void *ptr, size_t size)
{
    (void)opaque;
    if (!size) {
        js_free_rt(rt, ptr);
        return NULL;
    }
    return js_realloc_rt(rt, ptr, size);
}

mjs_val mjs_new_array_buffer(mjs_ctx *ctx, size_t len)
{
    uint8_t *p = js_mallocz(ctx, len ? len : 1);
    if (!p)
        return JS_EXCEPTION;
    return JS_NewArrayBuffer(ctx, p, len, 0, js_buf, NULL, false);
}

mjs_val mjs_new_array_buffer_copy(mjs_ctx *ctx, const void *data, size_t len)
{
    return JS_NewArrayBufferCopy(ctx, data, len);
}

// ------------------------------------------------------------------ classes
// QuickJS's finalizer and mark callbacks get the object; ours get its opaque pointer. One pair of
// callbacks serves every class, through this table indexed by class id.
#define MAX_CLASS_ID 1024
static struct {
    mjs_finalizer *fin;
    mjs_marker *mark;
} g_classes[MAX_CLASS_ID];

static void any_finalizer(JSRuntime *rt, JSValue val)
{
    JSClassID cid;
    void *p = JS_GetAnyOpaque(val, &cid);
    if (cid < MAX_CLASS_ID && g_classes[cid].fin)
        g_classes[cid].fin(rt, p);
}

static void any_mark(JSRuntime *rt, JSValueConst val, JS_MarkFunc *mf)
{
    JSClassID cid;
    void *p = JS_GetAnyOpaque(val, &cid);
    if (p && cid < MAX_CLASS_ID && g_classes[cid].mark)
        g_classes[cid].mark(rt, p, mf);
}

int mjs_class_register(mjs_ctx *ctx, mjs_class_id *id, const char *name, mjs_finalizer *fin, mjs_marker *mark)
{
    JSRuntime *rt = JS_GetRuntime(ctx);
    JS_NewClassID(rt, id);   // keeps an id already given
    if (*id >= MAX_CLASS_ID)
        return -1;
    g_classes[*id].fin = fin;
    g_classes[*id].mark = mark;
    if (JS_IsRegisteredClass(rt, *id))
        return 0;
    JSClassDef def = {name, .finalizer = any_finalizer, .gc_mark = mark ? any_mark : NULL};
    return JS_NewClass(rt, *id, &def);
}

mjs_val mjs_new_object_class(mjs_ctx *ctx, mjs_class_id id, void *opaque)
{
    JSValue v = JS_NewObjectClass(ctx, (int)id);
    if (!JS_IsException(v))
        JS_SetOpaque(v, opaque);
    return v;
}

mjs_val mjs_new_object_proto_class(mjs_ctx *ctx, mjs_val proto, mjs_class_id id, void *opaque)
{
    JSValue v = JS_NewObjectProtoClass(ctx, proto, id);
    if (!JS_IsException(v))
        JS_SetOpaque(v, opaque);
    return v;
}

mjs_val mjs_define_class(mjs_ctx *ctx, const char *name, mjs_class_id id, mjs_fn *ctor, int ctor_length,
                         const mjs_fn_entry *methods, int nmethods, const mjs_fn_entry *getters, int ngetters)
{
    JSValue proto = JS_NewObject(ctx);
    for (int i = 0; i < nmethods; i++)   // as JS_CFUNC_DEF: writable, configurable
        JS_DefinePropertyValueStr(ctx, proto, methods[i].name,
                                  JS_NewCFunction2(ctx, methods[i].fn, methods[i].name, methods[i].length, JS_CFUNC_generic, 0),
                                  JS_PROP_WRITABLE | JS_PROP_CONFIGURABLE);
    for (int i = 0; i < ngetters; i++) {   // as JS_CGETSET_DEF: configurable
        JSAtom a = JS_NewAtom(ctx, getters[i].name);
        JS_DefinePropertyGetSet(ctx, proto, a, JS_NewCFunction2(ctx, getters[i].fn, getters[i].name, 0, JS_CFUNC_generic, 0),
                                JS_UNDEFINED, JS_PROP_CONFIGURABLE);
        JS_FreeAtom(ctx, a);
    }
    JSValue fn = JS_NewCFunction2(ctx, ctor, name, ctor_length, JS_CFUNC_constructor, 0);
    JS_SetConstructor(ctx, fn, proto);
    JS_SetClassProto(ctx, id, JS_DupValue(ctx, proto));
    JSValue global = JS_GetGlobalObject(ctx);
    JS_SetPropertyStr(ctx, global, name, fn);
    JS_FreeValue(ctx, global);
    return proto;
}

mjs_val mjs_new_function(mjs_ctx *ctx, mjs_fn *fn, const char *name, int length)
{
    return JS_NewCFunction(ctx, fn, name, length);
}

mjs_val mjs_new_function_data(mjs_ctx *ctx, mjs_fn_data *fn, const char *name, int length, int magic, int ndata,
                              mjs_val *data)
{
    (void)name;
    return JS_NewCFunctionData(ctx, fn, length, magic, ndata, data);
}
