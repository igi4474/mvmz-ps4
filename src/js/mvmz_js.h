#pragma once
// The JS engine layer (docs/JSC-STUDY.md §5, §14): what our native bindings use of the engine, for
// QuickJS (default) and JavaScriptCore (MVMZ_JS_JSC defined). A binding is written once against
// this header and compiled once per engine; on QuickJS everything here maps to the same calls the
// bindings made before (inline, no cost).
//
// Values. mjs_val is the engine's value. Temporaries follow QuickJS's rules (mjs_free what you
// own, mjs_dup to keep); on JSC those two do nothing, the GC finds temporaries on the stack.
// A value kept in C memory beyond the call is an mjs_ref: written only with mjs_ref_set /
// mjs_ref_init / mjs_ref_clear, released in finalizers with mjs_ref_free_rt, and reported by the
// class's mark callback with mjs_ref_mark (both engines trace it; on JSC a slot set without an
// owner object is protected instead, until mjs_ref_clear).
//
// Natives. MJS_FN(name) defines one; it reads its arguments from argv (padded with undefined up to
// the length it was registered with) and returns a new value, or MJS_EXCEPTION after mjs_throw_*.
// Conversions that fail leave an exception pending (as in QuickJS): mjs_clear_exception drops it.
//
// Classes. mjs_class_register gives a class id; objects of the class carry an opaque pointer, the
// finalizer gets it back. mjs_define_class makes the global constructor and its prototype.
//
// SPDX-License-Identifier: GPL-3.0-or-later
#include <stddef.h>
#include <stdint.h>
#include <string.h>

enum {   // typed array kinds (QuickJS's numbering)
    MJS_TA_UINT8C = 0,
    MJS_TA_INT8,
    MJS_TA_UINT8,
    MJS_TA_INT16,
    MJS_TA_UINT16,
    MJS_TA_INT32,
    MJS_TA_UINT32,
    MJS_TA_BIG_INT64,
    MJS_TA_BIG_UINT64,
    MJS_TA_FLOAT16,
    MJS_TA_FLOAT32,
    MJS_TA_FLOAT64,
};

#ifndef MVMZ_JS_JSC
// =============================================================================== QuickJS
#include "quickjs.h"

#define MJS_ENGINE_NAME "QuickJS"
typedef JSContext mjs_ctx;
typedef JSRuntime mjs_rt;
typedef JSValue mjs_val;
typedef JSValue mjs_ref;
typedef JSClassID mjs_class_id;
typedef JS_MarkFunc mjs_mark_func;

#define MJS_UNDEFINED JS_UNDEFINED
#define MJS_NULL JS_NULL
#define MJS_EXCEPTION JS_EXCEPTION
#define MJS_TRUE JS_TRUE
#define MJS_FALSE JS_FALSE

#define MJS_FN(name) static JSValue name(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
#define MJS_FN_DATA(name)                                                                                \
    static JSValue name(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv, int magic, \
                        JSValue *data)
typedef JSCFunction mjs_fn;
typedef JSCFunctionData mjs_fn_data;

static inline mjs_val mjs_dup(mjs_ctx *ctx, mjs_val v) { return JS_DupValue(ctx, v); }
static inline void mjs_free(mjs_ctx *ctx, mjs_val v) { JS_FreeValue(ctx, v); }

static inline int mjs_is_undefined(mjs_val v) { return JS_IsUndefined(v); }
static inline int mjs_is_null(mjs_val v) { return JS_IsNull(v); }
static inline int mjs_is_exception(mjs_val v) { return JS_IsException(v); }
static inline int mjs_is_object(mjs_val v) { return JS_IsObject(v); }
static inline int mjs_is_string(mjs_val v) { return JS_IsString(v); }
static inline int mjs_is_number(mjs_val v) { return JS_IsNumber(v); }
static inline int mjs_is_function(mjs_ctx *ctx, mjs_val v) { return JS_IsFunction(ctx, v); }
static inline int mjs_is_error(mjs_ctx *ctx, mjs_val v) { (void)ctx; return JS_IsError(v); }
static inline int mjs_same_object(mjs_val a, mjs_val b)
{
    return JS_IsObject(a) && JS_IsObject(b) && JS_VALUE_GET_PTR(a) == JS_VALUE_GET_PTR(b);
}

static inline mjs_val mjs_new_bool(mjs_ctx *ctx, int b) { return JS_NewBool(ctx, b); }
static inline mjs_val mjs_new_int32(mjs_ctx *ctx, int32_t i) { return JS_NewInt32(ctx, i); }
static inline mjs_val mjs_new_uint32(mjs_ctx *ctx, uint32_t i) { return JS_NewUint32(ctx, i); }
static inline mjs_val mjs_new_int64(mjs_ctx *ctx, int64_t i) { return JS_NewInt64(ctx, i); }
static inline mjs_val mjs_new_float64(mjs_ctx *ctx, double d) { return JS_NewFloat64(ctx, d); }
static inline mjs_val mjs_new_string(mjs_ctx *ctx, const char *s) { return JS_NewString(ctx, s); }
static inline mjs_val mjs_new_string_len(mjs_ctx *ctx, const char *s, size_t len) { return JS_NewStringLen(ctx, s, len); }
// an Error object (no message: set "message" and other properties), thrown with mjs_throw
static inline mjs_val mjs_new_error(mjs_ctx *ctx) { return JS_NewError(ctx); }
// takes v; returns MJS_EXCEPTION
static inline mjs_val mjs_throw(mjs_ctx *ctx, mjs_val v) { return JS_Throw(ctx, v); }

static inline mjs_val mjs_get_exception(mjs_ctx *ctx) { return JS_GetException(ctx); }
static inline void mjs_clear_exception(mjs_ctx *ctx) { JS_FreeValue(ctx, JS_GetException(ctx)); }
static inline mjs_val mjs_throw_out_of_memory(mjs_ctx *ctx) { return JS_ThrowOutOfMemory(ctx); }
static inline mjs_val mjs_throw_type_error(mjs_ctx *ctx, const char *msg) { return JS_ThrowTypeError(ctx, "%s", msg); }
static inline mjs_val mjs_throw_range_error(mjs_ctx *ctx, const char *msg) { return JS_ThrowRangeError(ctx, "%s", msg); }

static inline int mjs_to_int32(mjs_ctx *ctx, int32_t *r, mjs_val v) { return JS_ToInt32(ctx, r, v); }
static inline int mjs_to_float64(mjs_ctx *ctx, double *r, mjs_val v) { return JS_ToFloat64(ctx, r, v); }
// Saturated at the ends (NaN 0), on both engines: QuickJS's own JS_ToInt64 wraps modulo 2^64, so
// an offset of 2^64 would read as 0 there and be refused on JSC.
static inline int mjs_to_int64(mjs_ctx *ctx, int64_t *r, mjs_val v)
{
    if (JS_VALUE_GET_TAG(v) == JS_TAG_INT) {
        *r = JS_VALUE_GET_INT(v);
        return 0;
    }
    double d;
    if (JS_ToFloat64(ctx, &d, v)) {
        *r = 0;
        return -1;
    }
    *r = d != d ? 0 : d >= 9223372036854775807.0 ? INT64_MAX : d <= -9223372036854775808.0 ? INT64_MIN : (int64_t)d;
    return 0;
}
static inline int mjs_to_bool(mjs_ctx *ctx, mjs_val v) { return JS_ToBool(ctx, v); }
// Fast paths for natives' numeric arguments: a failed conversion gives 0 and no pending exception.
static inline int32_t mjs_arg_int32(mjs_ctx *ctx, mjs_val v)
{
    if (JS_VALUE_GET_TAG(v) == JS_TAG_INT)
        return JS_VALUE_GET_INT(v);
    int32_t r = 0;
    if (JS_ToInt32(ctx, &r, v))
        JS_FreeValue(ctx, JS_GetException(ctx));
    return r;
}
static inline double mjs_arg_float64(mjs_ctx *ctx, mjs_val v)
{
    if (JS_VALUE_GET_TAG(v) == JS_TAG_INT)
        return JS_VALUE_GET_INT(v);
    double r = 0;
    if (JS_ToFloat64(ctx, &r, v))
        JS_FreeValue(ctx, JS_GetException(ctx));
    return r;
}
static inline const char *mjs_to_cstring_len(mjs_ctx *ctx, size_t *len, mjs_val v) { return JS_ToCStringLen(ctx, len, v); }
static inline const char *mjs_to_cstring(mjs_ctx *ctx, mjs_val v) { return JS_ToCString(ctx, v); }
// v as a string in UTF-16 code units (lone surrogates kept), malloc'd (free()); NULL with a
// pending exception on failure
uint16_t *mjs_to_utf16(mjs_ctx *ctx, mjs_val v, size_t *n);
static inline void mjs_free_cstring(mjs_ctx *ctx, const char *s) { JS_FreeCString(ctx, s); }

static inline mjs_val mjs_get_global(mjs_ctx *ctx) { return JS_GetGlobalObject(ctx); }
static inline mjs_val mjs_new_object(mjs_ctx *ctx) { return JS_NewObject(ctx); }
static inline mjs_val mjs_new_array(mjs_ctx *ctx) { return JS_NewArray(ctx); }
static inline mjs_val mjs_get_property_str(mjs_ctx *ctx, mjs_val o, const char *name) { return JS_GetPropertyStr(ctx, o, name); }
// takes v
static inline int mjs_set_property_str(mjs_ctx *ctx, mjs_val o, const char *name, mjs_val v) { return JS_SetPropertyStr(ctx, o, name, v); }
// takes v; enumerable, not writable or configurable
static inline int mjs_define_property_value_str(mjs_ctx *ctx, mjs_val o, const char *name, mjs_val v)
{
    return JS_DefinePropertyValueStr(ctx, o, name, v, JS_PROP_ENUMERABLE);
}
static inline mjs_val mjs_get_property_uint32(mjs_ctx *ctx, mjs_val o, uint32_t i) { return JS_GetPropertyUint32(ctx, o, i); }
static inline int mjs_set_property_uint32(mjs_ctx *ctx, mjs_val o, uint32_t i, mjs_val v) { return JS_SetPropertyUint32(ctx, o, i, v); }
static inline int mjs_get_length(mjs_ctx *ctx, mjs_val o, int64_t *n) { return JS_GetLength(ctx, o, n); }
static inline mjs_val mjs_call(mjs_ctx *ctx, mjs_val fn, mjs_val this_val, int argc, mjs_val *argv)
{
    return JS_Call(ctx, fn, this_val, argc, argv);
}

// Typed arrays and array buffers. Kind of a typed array (MJS_TA_*), -1 if v is not one.
static inline int mjs_typed_array_type(mjs_val v) { return JS_GetTypedArrayType(v); }
// Bytes of an ArrayBuffer or of a typed array / DataView (its own range). 0 = ok; else -1 and no
// pending exception. The pointer is for this call: on JSC a small typed array's bytes move when a
// script first reads its .buffer.
int mjs_get_bytes(mjs_ctx *ctx, mjs_val v, uint8_t **p, size_t *len);
// As mjs_get_bytes, for a pointer kept while v is alive and not detached (canvas surfaces).
int mjs_get_bytes_kept(mjs_ctx *ctx, mjs_val v, uint8_t **p, size_t *len);
// An ArrayBuffer's bytes only: NULL and a pending TypeError for anything else.
static inline uint8_t *mjs_get_array_buffer(mjs_ctx *ctx, size_t *len, mjs_val v) { return JS_GetArrayBuffer(ctx, len, v); }
// A new typed array of kind `type` holding a copy of the bytes.
mjs_val mjs_new_typed_array_copy(mjs_ctx *ctx, int type, const void *data, size_t bytes);
// A new typed array of kind `type` over the whole of an ArrayBuffer.
static inline mjs_val mjs_new_typed_array_over(mjs_ctx *ctx, mjs_val buffer, int type)
{
    return JS_NewTypedArray(ctx, 1, &buffer, (JSTypedArrayEnum)type);
}
// A new ArrayBuffer over malloc'd memory, freed with free() when the buffer is collected. On
// failure (MJS_EXCEPTION) the memory is freed too, once, on both engines: the caller never frees it.
mjs_val mjs_new_array_buffer_malloced(mjs_ctx *ctx, void *data, size_t len);
// A new zero-filled ArrayBuffer in the engine's own memory (counted by its collector); fill it
// through mjs_get_bytes.
mjs_val mjs_new_array_buffer(mjs_ctx *ctx, size_t len);
// A new ArrayBuffer holding a copy of the bytes.
mjs_val mjs_new_array_buffer_copy(mjs_ctx *ctx, const void *data, size_t len);

// A value kept beyond the call where an mjs_ref slot does not fit (values moved between queue
// slots): mjs_keep it when storing, mjs_unkeep it when dropping, once each.
static inline mjs_val mjs_keep(mjs_ctx *ctx, mjs_val v) { return JS_DupValue(ctx, v); }
static inline void mjs_unkeep(mjs_ctx *ctx, mjs_val v) { JS_FreeValue(ctx, v); }
// Runs one pending job (promise reaction, queued microtask): 1 ran, 0 none, -1 it threw (the
// exception is pending).
static inline int mjs_run_pending_job(mjs_ctx *ctx)
{
    JSContext *jctx;
    return JS_ExecutePendingJob(JS_GetRuntime(ctx), &jctx);
}

// Stored references
static inline void mjs_ref_init(mjs_ref *slot) { *slot = JS_NULL; }
// slot = v if v is an object, else null; `owner` is the object whose class marks the slot.
static inline void mjs_ref_set(mjs_ctx *ctx, mjs_val owner, mjs_ref *slot, mjs_val v)
{
    (void)owner;
    mjs_ref old = *slot;
    *slot = JS_IsObject(v) ? JS_DupValue(ctx, v) : JS_NULL;
    JS_FreeValue(ctx, old);
}
static inline void mjs_ref_clear(mjs_ctx *ctx, mjs_ref *slot)
{
    JS_FreeValue(ctx, *slot);
    *slot = JS_NULL;
}
static inline void mjs_ref_free_rt(mjs_rt *rt, mjs_ref *slot)
{
    JS_FreeValueRT(rt, *slot);
    *slot = JS_NULL;
}
static inline void mjs_ref_mark(mjs_rt *rt, mjs_ref *slot, mjs_mark_func *mf) { JS_MarkValue(rt, *slot, mf); }

// Classes
static inline void *mjs_get_opaque(mjs_val v, mjs_class_id id) { return JS_GetOpaque(v, id); }
// as mjs_get_opaque, but throws a TypeError (and returns NULL) if v is not of the class
static inline void *mjs_get_opaque2(mjs_ctx *ctx, mjs_val v, mjs_class_id id) { return JS_GetOpaque2(ctx, v, id); }
// the native memory an object of ours holds now (pixels, GL storage): see the JSC section. QuickJS
// frees objects when their last reference goes, so it needs no hint.
static inline void mjs_set_extra_memory(mjs_ctx *ctx, mjs_val obj, size_t bytes)
{
    (void)ctx, (void)obj, (void)bytes;
}

#else
// =============================================================================== JavaScriptCore
// The bindings run inside JSC's lock (natives are JSC native functions made by mvmz_js_jsc.cpp).
// A JSValueRef is the encoded 64-bit JSValue (APICast.h); immediates are built and read here.
#define MJS_ENGINE_NAME "JavaScriptCore"
typedef struct OpaqueJSContext mjs_ctx;
typedef struct mjs_rt mjs_rt;   // not used: finalizers get NULL
typedef const struct OpaqueJSValue *mjs_val;
typedef mjs_val mjs_ref;
typedef uint32_t mjs_class_id;
typedef struct mjs_mark_func mjs_mark_func;

#define MJS_V(bits) ((mjs_val)(uintptr_t)(bits))
#define MJS_BITS(v) ((uint64_t)(uintptr_t)(v))
#define MJS_NUMBER_TAG 0xfffe000000000000ull
#define MJS_DOUBLE_OFFSET (1ull << 49)
#define MJS_NOT_CELL_MASK (MJS_NUMBER_TAG | 2ull)
#define MJS_UNDEFINED MJS_V(0xa)
#define MJS_NULL MJS_V(0x2)
#define MJS_EXCEPTION MJS_V(0)
#define MJS_TRUE MJS_V(0x7)
#define MJS_FALSE MJS_V(0x6)

#define MJS_FN(name) static mjs_val name(mjs_ctx *ctx, mjs_val this_val, int argc, mjs_val *argv)
#define MJS_FN_DATA(name) \
    static mjs_val name(mjs_ctx *ctx, mjs_val this_val, int argc, mjs_val *argv, int magic, mjs_val *data)
typedef mjs_val mjs_fn(mjs_ctx *ctx, mjs_val this_val, int argc, mjs_val *argv);
typedef mjs_val mjs_fn_data(mjs_ctx *ctx, mjs_val this_val, int argc, mjs_val *argv, int magic, mjs_val *data);

// the JSC side links next to the QuickJS one (one program can hold both): its own symbol names
#define mjs_get_opaque mjs_jsc_get_opaque
#define mjs_get_opaque2 mjs_jsc_get_opaque2
#define mjs_set_extra_memory mjs_jsc_set_extra_memory
#define mjs_new_string mjs_jsc_new_string
#define mjs_new_string_len mjs_jsc_new_string_len
#define mjs_keep mjs_jsc_keep
#define mjs_unkeep mjs_jsc_unkeep
#define mjs_run_pending_job mjs_jsc_run_pending_job
#define mjs_to_utf16 mjs_jsc_to_utf16
#define mjs_new_error mjs_jsc_new_error
#define mjs_throw mjs_jsc_throw
#define mjs_get_array_buffer mjs_jsc_get_array_buffer
#define mjs_get_exception mjs_jsc_get_exception
#define mjs_clear_exception mjs_jsc_clear_exception
#define mjs_throw_out_of_memory mjs_jsc_throw_out_of_memory
#define mjs_throw_type_error mjs_jsc_throw_type_error
#define mjs_throw_range_error mjs_jsc_throw_range_error
#define mjs_to_cstring_len mjs_jsc_to_cstring_len
#define mjs_free_cstring mjs_jsc_free_cstring
#define mjs_get_global mjs_jsc_get_global
#define mjs_new_object mjs_jsc_new_object
#define mjs_new_array mjs_jsc_new_array
#define mjs_get_property_str mjs_jsc_get_property_str
#define mjs_set_property_str mjs_jsc_set_property_str
#define mjs_define_property_value_str mjs_jsc_define_property_value_str
#define mjs_get_property_uint32 mjs_jsc_get_property_uint32
#define mjs_set_property_uint32 mjs_jsc_set_property_uint32
#define mjs_get_length mjs_jsc_get_length
#define mjs_call mjs_jsc_call
#define mjs_typed_array_type mjs_jsc_typed_array_type
#define mjs_get_bytes mjs_jsc_get_bytes
#define mjs_get_bytes_kept mjs_jsc_get_bytes_kept
#define mjs_new_typed_array_copy mjs_jsc_new_typed_array_copy
#define mjs_new_typed_array_over mjs_jsc_new_typed_array_over
#define mjs_is_function mjs_jsc_is_function
#define mjs_is_error mjs_jsc_is_error
#define mjs_new_array_buffer_malloced mjs_jsc_new_array_buffer_malloced
#define mjs_new_array_buffer mjs_jsc_new_array_buffer
#define mjs_new_array_buffer_copy mjs_jsc_new_array_buffer_copy
#define mjs_ref_mark mjs_jsc_ref_mark
#define mjs_class_register mjs_jsc_class_register
#define mjs_new_object_class mjs_jsc_new_object_class
#define mjs_new_object_proto_class mjs_jsc_new_object_proto_class
#define mjs_define_class mjs_jsc_define_class
#define mjs_new_function mjs_jsc_new_function
#define mjs_new_engine mjs_jsc_new_engine
#define mjs_free_engine mjs_jsc_free_engine
#define mjs_engine_name mjs_jsc_engine_name
#define mjs_set_date_now mjs_jsc_set_date_now
#define mjs_eval_script mjs_jsc_eval_script
#define mjs_eval mjs_jsc_eval
#define mjs_run_gc mjs_jsc_run_gc
#define mjs_enter mjs_jsc_enter
#define mjs_leave mjs_jsc_leave
#define mjs_heap_bytes mjs_jsc_heap_bytes
#define mjs_heap_extra_bytes mjs_jsc_heap_extra_bytes
#define mjs_set_rejection_tracker mjs_jsc_set_rejection_tracker
#define mjs_new_function_data mjs_jsc_new_function_data

#ifdef __cplusplus
extern "C" {
#endif
// out of line (mvmz_js_jsc.cpp)
int mjs_jsc_is_object(mjs_val v);
double mjs_jsc_to_number_slow(mjs_ctx *ctx, mjs_val v, int *failed);
int mjs_jsc_to_bool_slow(mjs_ctx *ctx, mjs_val v);
void mjs_jsc_ref_set(mjs_ctx *ctx, mjs_val owner, mjs_ref *slot, mjs_val v);
void mjs_jsc_ref_clear(mjs_ctx *ctx, mjs_ref *slot);
void *mjs_get_opaque(mjs_val v, mjs_class_id id);
void *mjs_get_opaque2(mjs_ctx *ctx, mjs_val v, mjs_class_id id);
// the native memory an object of ours (mjs_new_object_class) holds now, in bytes: pixels, canvas
// surfaces, GL storage. JSC's collector sees only its own heap: a growth is reported as memory
// allocated (it brings the next collection closer) and the total as the object's extra memory
// each time it is marked (it counts in the heap size that paces collections), so objects holding
// large native buffers are collected on time.
void mjs_set_extra_memory(mjs_ctx *ctx, mjs_val obj, size_t bytes);
mjs_val mjs_new_string(mjs_ctx *ctx, const char *s);
mjs_val mjs_new_string_len(mjs_ctx *ctx, const char *s, size_t len);
mjs_val mjs_keep(mjs_ctx *ctx, mjs_val v);
void mjs_unkeep(mjs_ctx *ctx, mjs_val v);
int mjs_run_pending_job(mjs_ctx *ctx);
uint16_t *mjs_to_utf16(mjs_ctx *ctx, mjs_val v, size_t *n);
mjs_val mjs_new_error(mjs_ctx *ctx);
mjs_val mjs_throw(mjs_ctx *ctx, mjs_val v);
uint8_t *mjs_get_array_buffer(mjs_ctx *ctx, size_t *len, mjs_val v);
mjs_val mjs_get_exception(mjs_ctx *ctx);
void mjs_clear_exception(mjs_ctx *ctx);
mjs_val mjs_throw_out_of_memory(mjs_ctx *ctx);
mjs_val mjs_throw_type_error(mjs_ctx *ctx, const char *msg);
mjs_val mjs_throw_range_error(mjs_ctx *ctx, const char *msg);
const char *mjs_to_cstring_len(mjs_ctx *ctx, size_t *len, mjs_val v);
void mjs_free_cstring(mjs_ctx *ctx, const char *s);
mjs_val mjs_get_global(mjs_ctx *ctx);
mjs_val mjs_new_object(mjs_ctx *ctx);
mjs_val mjs_new_array(mjs_ctx *ctx);
mjs_val mjs_get_property_str(mjs_ctx *ctx, mjs_val o, const char *name);
int mjs_set_property_str(mjs_ctx *ctx, mjs_val o, const char *name, mjs_val v);
int mjs_define_property_value_str(mjs_ctx *ctx, mjs_val o, const char *name, mjs_val v);
mjs_val mjs_get_property_uint32(mjs_ctx *ctx, mjs_val o, uint32_t i);
int mjs_set_property_uint32(mjs_ctx *ctx, mjs_val o, uint32_t i, mjs_val v);
int mjs_get_length(mjs_ctx *ctx, mjs_val o, int64_t *n);
mjs_val mjs_call(mjs_ctx *ctx, mjs_val fn, mjs_val this_val, int argc, mjs_val *argv);
int mjs_typed_array_type(mjs_val v);
int mjs_get_bytes(mjs_ctx *ctx, mjs_val v, uint8_t **p, size_t *len);
int mjs_get_bytes_kept(mjs_ctx *ctx, mjs_val v, uint8_t **p, size_t *len);
mjs_val mjs_new_typed_array_copy(mjs_ctx *ctx, int type, const void *data, size_t bytes);
mjs_val mjs_new_typed_array_over(mjs_ctx *ctx, mjs_val buffer, int type);
int mjs_is_function(mjs_ctx *ctx, mjs_val v);
int mjs_is_error(mjs_ctx *ctx, mjs_val v);
mjs_val mjs_new_array_buffer_malloced(mjs_ctx *ctx, void *data, size_t len);
mjs_val mjs_new_array_buffer(mjs_ctx *ctx, size_t len);
mjs_val mjs_new_array_buffer_copy(mjs_ctx *ctx, const void *data, size_t len);
void mjs_ref_mark(mjs_rt *rt, mjs_ref *slot, mjs_mark_func *mf);
#ifdef __cplusplus
}
#endif

static inline mjs_val mjs_dup(mjs_ctx *ctx, mjs_val v) { (void)ctx; return v; }
static inline void mjs_free(mjs_ctx *ctx, mjs_val v) { (void)ctx, (void)v; }

static inline int mjs_is_undefined(mjs_val v) { return MJS_BITS(v) == 0xa; }
static inline int mjs_is_null(mjs_val v) { return MJS_BITS(v) == 0x2; }
static inline int mjs_is_exception(mjs_val v) { return MJS_BITS(v) == 0; }
static inline int mjs_is_cell(mjs_val v) { return MJS_BITS(v) && !(MJS_BITS(v) & MJS_NOT_CELL_MASK); }
static inline int mjs_is_object(mjs_val v) { return mjs_is_cell(v) && mjs_jsc_is_object(v); }
static inline int mjs_is_number(mjs_val v) { return (MJS_BITS(v) & MJS_NUMBER_TAG) != 0; }
static inline int mjs_is_string(mjs_val v) { return mjs_is_cell(v) && !mjs_jsc_is_object(v); }   // (no symbols or bigints come here)
static inline int mjs_same_object(mjs_val a, mjs_val b) { return a == b && mjs_is_cell(a); }

static inline mjs_val mjs_new_bool(mjs_ctx *ctx, int b) { (void)ctx; return b ? MJS_TRUE : MJS_FALSE; }
static inline mjs_val mjs_new_int32(mjs_ctx *ctx, int32_t i) { (void)ctx; return MJS_V(MJS_NUMBER_TAG | (uint32_t)i); }
static inline mjs_val mjs_new_float64(mjs_ctx *ctx, double d)
{
    (void)ctx;
    if (d >= -2147483648.0 && d < 2147483648.0) {
        int32_t i = (int32_t)d;
        if ((double)i == d && !(i == 0 && __builtin_signbit(d)))
            return MJS_V(MJS_NUMBER_TAG | (uint32_t)i);
    }
    uint64_t b;
    if (d != d)
        b = 0x7ff8000000000000ull;   // the one NaN JSC keeps
    else
        memcpy(&b, &d, sizeof b);
    return MJS_V(b + MJS_DOUBLE_OFFSET);
}
static inline mjs_val mjs_new_uint32(mjs_ctx *ctx, uint32_t i) { return mjs_new_float64(ctx, i); }
static inline mjs_val mjs_new_int64(mjs_ctx *ctx, int64_t i) { return mjs_new_float64(ctx, (double)i); }

// a number's value (int32 or double), no conversion
static inline double mjs_jsc_num(mjs_val v)
{
    uint64_t b = MJS_BITS(v);
    if ((b & MJS_NUMBER_TAG) == MJS_NUMBER_TAG)
        return (int32_t)(uint32_t)b;
    b -= MJS_DOUBLE_OFFSET;
    double d;
    memcpy(&d, &b, sizeof d);
    return d;
}
static inline int mjs_to_float64(mjs_ctx *ctx, double *r, mjs_val v)
{
    if (mjs_is_number(v)) {
        *r = mjs_jsc_num(v);
        return 0;
    }
    int failed = 0;
    *r = mjs_jsc_to_number_slow(ctx, v, &failed);
    return failed ? -1 : 0;
}
static inline int mjs_to_int64(mjs_ctx *ctx, int64_t *r, mjs_val v)
{
    double d;
    if (mjs_to_float64(ctx, &d, v)) {
        *r = 0;
        return -1;
    }
    // NaN 0, saturated at the ends (the QuickJS side does the same)
    *r = d != d ? 0 : d >= 9223372036854775807.0 ? INT64_MAX : d <= -9223372036854775808.0 ? INT64_MIN : (int64_t)d;
    return 0;
}
static inline int32_t mjs_jsc_double_to_int32(double d)
{
    if (d > -2147483649.0 && d < 2147483648.0)
        return (int32_t)d;
    if (d != d || d == 1.0 / 0.0 || d == -1.0 / 0.0)
        return 0;
    double m = __builtin_fmod(__builtin_trunc(d), 4294967296.0);   // ToInt32: modulo 2^32
    if (m < 0)
        m += 4294967296.0;
    return (int32_t)(uint32_t)m;
}
static inline int mjs_to_int32(mjs_ctx *ctx, int32_t *r, mjs_val v)
{
    uint64_t b = MJS_BITS(v);
    if ((b & MJS_NUMBER_TAG) == MJS_NUMBER_TAG) {
        *r = (int32_t)(uint32_t)b;
        return 0;
    }
    double d;
    if (mjs_to_float64(ctx, &d, v)) {
        *r = 0;
        return -1;
    }
    *r = mjs_jsc_double_to_int32(d);
    return 0;
}
static inline int32_t mjs_arg_int32(mjs_ctx *ctx, mjs_val v)
{
    int32_t r;
    if (mjs_to_int32(ctx, &r, v))
        mjs_clear_exception(ctx);
    return r;
}
static inline double mjs_arg_float64(mjs_ctx *ctx, mjs_val v)
{
    double r;
    if (mjs_to_float64(ctx, &r, v)) {
        mjs_clear_exception(ctx);
        r = 0;
    }
    return r;
}
static inline int mjs_to_bool(mjs_ctx *ctx, mjs_val v)
{
    uint64_t b = MJS_BITS(v);
    if (b == 0x7)
        return 1;
    if (b == 0x6 || b == 0xa || b == 0x2)
        return 0;
    if (mjs_is_number(v)) {
        double d = mjs_jsc_num(v);
        return d == d && d != 0;
    }
    return mjs_jsc_to_bool_slow(ctx, v);
}
static inline const char *mjs_to_cstring(mjs_ctx *ctx, mjs_val v) { return mjs_to_cstring_len(ctx, NULL, v); }

static inline void mjs_ref_init(mjs_ref *slot) { *slot = MJS_NULL; }
static inline void mjs_ref_set(mjs_ctx *ctx, mjs_val owner, mjs_ref *slot, mjs_val v)
{
    (void)owner;
    if (*slot != v)   // rebinding the same object is the common case: nothing to do
        mjs_jsc_ref_set(ctx, owner, slot, v);
}
// only for slots set without an owner (protected values); an owned slot is set to null instead
static inline void mjs_ref_clear(mjs_ctx *ctx, mjs_ref *slot)
{
    if (*slot != MJS_NULL)
        mjs_jsc_ref_clear(ctx, slot);
}
// In finalizers: JSC keeps protected values until unprotected, and a finalizer may run while the
// heap is being torn down, so the value is only forgotten here (see mvmz_js_jsc.cpp).
static inline void mjs_ref_free_rt(mjs_rt *rt, mjs_ref *slot) { (void)rt; *slot = MJS_NULL; }
#endif

// =============================================================================== both engines
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
    const char *name;
    mjs_fn *fn;
    int length;
} mjs_fn_entry;

typedef void mjs_finalizer(mjs_rt *rt, void *opaque);
typedef void mjs_marker(mjs_rt *rt, void *opaque, mjs_mark_func *mf);

// Registers a class (once per runtime; again for each new runtime). Returns 0 on success.
int mjs_class_register(mjs_ctx *ctx, mjs_class_id *id, const char *name, mjs_finalizer *fin, mjs_marker *mark);
// A new object of the class with the class's prototype, holding opaque (the finalizer frees it).
mjs_val mjs_new_object_class(mjs_ctx *ctx, mjs_class_id id, void *opaque);
// The same with another prototype (a constructor's new.target.prototype).
mjs_val mjs_new_object_proto_class(mjs_ctx *ctx, mjs_val proto, mjs_class_id id, void *opaque);
// globalThis[name]: a constructor (ctor gets new.target as this_val) whose prototype holds the
// methods and read-only accessors (getters: natives called with no arguments); also the class's
// prototype for mjs_new_object_class. Returns the prototype (owned by the caller).
mjs_val mjs_define_class(mjs_ctx *ctx, const char *name, mjs_class_id id, mjs_fn *ctor, int ctor_length,
                         const mjs_fn_entry *methods, int nmethods, const mjs_fn_entry *getters, int ngetters);
// A function; data[0..ndata) is kept with it (the function owns its copies).
mjs_val mjs_new_function(mjs_ctx *ctx, mjs_fn *fn, const char *name, int length);

// ---- the engine
// A new engine (QuickJS: runtime + context; JSC: a global context) with the settings the runtime
// needs (QuickJS: 4 MB stack limit). NULL on failure.
mjs_ctx *mjs_new_engine(void);
void mjs_free_engine(mjs_ctx *ctx);
const char *mjs_engine_name(void);   // "QuickJS <version>" / "JavaScriptCore <version>"
// Date.now() and new Date() read fn (ms since 1970); NULL: the system clock. Engine-wide.
void mjs_set_date_now(int64_t (*fn)(void));
// Runs a script in the global scope. 0, or -1 with the exception pending. *compile_ms (optional):
// its compile time, -1 where the engine compiles lazily (JSC).
int mjs_eval_script(mjs_ctx *ctx, const char *src, size_t len, const char *name, double *compile_ms);
// The same, returning the completion value (or MJS_EXCEPTION). QuickJS needs src[len] == 0.
mjs_val mjs_eval(mjs_ctx *ctx, const char *src, size_t len, const char *name);
// A full collection now.
void mjs_run_gc(mjs_ctx *ctx);
// The host's turn with the engine (JSC: its API lock; QuickJS: nothing). The layer's calls outside
// a native function (the frame loop, worker callbacks) must be inside one; JSC runs the pending
// microtasks when the outermost one ends. Leave it while idle (present, sleep): JSC's collector
// threads wait for it. Nests.
void mjs_enter(mjs_ctx *ctx);
void mjs_leave(mjs_ctx *ctx);
// Bytes the JS heap holds (QuickJS: its malloc total; JSC: heap size, with reported extra memory).
size_t mjs_heap_bytes(mjs_ctx *ctx);
// Memory outside the heap the collector counts (JSC: ArrayBuffer storage and reported memory;
// QuickJS: 0, its malloc size includes everything)
size_t mjs_heap_extra_bytes(mjs_ctx *ctx);
// Promise rejections: QuickJS calls fn when a promise is rejected without a handler (handled 0)
// and when a handler is added later (handled 1); JSC calls it (handled 0) only for promises still
// unhandled once the microtask queue is empty. Report at the end of the frame for the same result.
typedef void mjs_rejection_fn(mjs_ctx *ctx, mjs_val promise, mjs_val reason, int handled);
void mjs_set_rejection_tracker(mjs_ctx *ctx, mjs_rejection_fn *fn);
mjs_val mjs_new_function_data(mjs_ctx *ctx, mjs_fn_data *fn, const char *name, int length, int magic, int ndata,
                              mjs_val *data);
#ifdef __cplusplus
}
#endif
