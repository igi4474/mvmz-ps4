// The JS engine layer on JavaScriptCore (src/js/mvmz_js.h, MVMZ_JS_JSC). docs/JSC-STUDY.md §14.2.
//
// Natives are JSC native functions (JSNativeStdFunction) that call our C signature with JSC's lock
// held and the arguments read from the call frame: the public C API's callbacks drop and retake the
// lock around every call, 10 to 20 times QuickJS's cost per call on the PS4.
//
// Objects of our classes are plain JSC objects (MvmzObject, a JSDestructibleObject) holding the
// opaque pointer and the class id: the C API's class objects (JSCallbackObject) prohibit property
// caching, which would make every `gl.method` lookup slow.
//
// Stored references (mjs_ref) with an owner (one of our objects whose class has a mark callback)
// are traced as in QuickJS: the object's visitChildren calls the class's mark callback, and
// mjs_ref_set gives the write barrier. Those without one (jobs, globals) are protected values
// (Heap::protect) until mjs_ref_clear. A slot keeps one kind: it is set with its owner, or always
// without. Finalizers only forget their references (mjs_ref_free_rt). Until run J the owned ones
// were protected too, and a finalizer cannot unprotect (it runs during sweeping): every Canvas 2D
// surface kept its pixels after its canvas died (mz-visu: +500 MB over 2000 frames).
//
// Rare operations (properties by name, strings, typed array creation, calls) go through the public
// C API, which takes the lock again (recursively).
//
// SPDX-License-Identifier: GPL-3.0-or-later
#include "cmakeconfig.h"

#include <JavaScriptCore/APICast.h>
#include <JavaScriptCore/CallFrameInlines.h>
#include <JavaScriptCore/Error.h>
#include <JavaScriptCore/ErrorInstance.h>
#include <JavaScriptCore/GetterSetter.h>
#include <JavaScriptCore/InitializeThreading.h>
#include <JavaScriptCore/JSArrayBuffer.h>
#include <JavaScriptCore/JSArrayBufferView.h>
#include <JavaScriptCore/JSCInlines.h>
#include <JavaScriptCore/JSDestructibleObject.h>
#include <JavaScriptCore/JSNativeStdFunction.h>
#include <JavaScriptCore/JavaScript.h>
#include <JavaScriptCore/JSContextRefPrivate.h>
#include <JavaScriptCore/OpaqueJSString.h>
#include <JavaScriptCore/PrivateName.h>
#include <JavaScriptCore/ObjectConstructor.h>
#include <JavaScriptCore/ThrowScope.h>
#include <JavaScriptCore/TypedArrayType.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wtf/DateMath.h>
#include <wtf/RAMSize.h>
extern "C" {
#include "host/log.h"
}

#include "js/mvmz_js.h"

using namespace JSC;

static inline JSValue J(mjs_val v) { return JSValue::decode(static_cast<EncodedJSValue>(MJS_BITS(v))); }
static inline mjs_val V(JSValue v) { return MJS_V(JSValue::encode(v)); }
static inline JSGlobalObject *G(mjs_ctx *ctx) { return toJS(reinterpret_cast<JSContextRef>(ctx)); }
static inline mjs_ctx *C(JSGlobalObject *g) { return reinterpret_cast<mjs_ctx *>(const_cast<OpaqueJSContext *>(toRef(g))); }
static inline JSContextRef R(mjs_ctx *ctx) { return reinterpret_cast<JSContextRef>(ctx); }

// ------------------------------------------------------------------ pending exception
// Set by mjs_throw_* and by failed conversions; a native returning MJS_EXCEPTION throws it. Held
// only between its creation and the native's return (no allocation in between in our natives).
static EncodedJSValue g_pending;

static void set_pending(JSValueRef exc) { g_pending = JSValue::encode(toJS(exc)); }

extern "C" mjs_val mjs_get_exception(mjs_ctx *ctx)
{
    (void)ctx;
    mjs_val v = MJS_V(g_pending ? g_pending : 0xa);
    g_pending = 0;
    return v;
}
extern "C" void mjs_clear_exception(mjs_ctx *ctx)
{
    (void)ctx;
    g_pending = 0;
}
extern "C" mjs_val mjs_throw_type_error(mjs_ctx *ctx, const char *msg)
{
    g_pending = JSValue::encode(createTypeError(G(ctx), String::fromUTF8(msg)));
    return MJS_EXCEPTION;
}
extern "C" mjs_val mjs_throw_range_error(mjs_ctx *ctx, const char *msg)
{
    g_pending = JSValue::encode(createRangeError(G(ctx), String::fromUTF8(msg)));
    return MJS_EXCEPTION;
}
extern "C" mjs_val mjs_throw_out_of_memory(mjs_ctx *ctx)
{
    g_pending = JSValue::encode(createOutOfMemoryError(G(ctx)));
    return MJS_EXCEPTION;
}

// ------------------------------------------------------------------ natives
static EncodedJSValue call_native(JSGlobalObject *g, CallFrame *frame, JSValue thisValue, unsigned length, mjs_fn *fn,
                                  mjs_fn_data *dfn, int magic, mjs_val *data)
{
    VM &vm = g->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);
    size_t argc = frame->argumentCount();
    mjs_val *argv = reinterpret_cast<mjs_val *>(frame->addressOfArgumentsStart());
    mjs_val padded[16];
    if (argc < length && length <= 16) {   // missing arguments read as undefined, as in QuickJS
        for (size_t i = 0; i < length; i++)  // (argc stays the number passed, as in QuickJS)
            padded[i] = i < argc ? argv[i] : MJS_UNDEFINED;
        argv = padded;
    }
    g_pending = 0;
    mjs_val r = fn ? fn(C(g), V(thisValue), (int)argc, argv) : dfn(C(g), V(thisValue), (int)argc, argv, magic, data);
    if (!MJS_BITS(r)) {
        JSValue e = g_pending ? JSValue::decode(g_pending) : JSValue(createTypeError(g, "native function failed"_s));
        g_pending = 0;
        throwException(g, scope, e);
        return encodedJSValue();
    }
    return JSValue::encode(J(r));
}

// The key under which a function keeps its data values: a private symbol, which scripts cannot
// see or reach (one VM per process).
static Identifier data_key(VM &vm)
{
    static PrivateName *name;
    if (!name)
        name = new PrivateName(PrivateName::PrivateSymbol, "mvmzFunctionData"_s);
    return Identifier::fromUid(vm, &name->uid());
}

static JSObject *make_function(JSGlobalObject *g, mjs_fn *fn, mjs_fn_data *dfn, const char *name, int length, int magic,
                               int ndata, mjs_val *data, NativeFunction ctor = callHostFunctionAsConstructor)
{
    VM &vm = g->vm();
    unsigned len = length > 0 ? (unsigned)length : 0;
    // The data values live as long as the function, and no longer: an array of them is a (private)
    // property of the function, so the collector traces them from it; the lambda keeps plain copies
    // for the calls (JSC does not move objects). Protecting them instead kept them, and whatever
    // they reach (a WebGL context, its canvas), alive for good.
    std::vector<mjs_val> d(data, data + (ndata > 0 ? ndata : 0));
    JSNativeStdFunction *f = JSNativeStdFunction::create(
        vm, g, len, String::fromUTF8(name ? name : ""),
        [fn, dfn, len, magic, d](JSGlobalObject *gg, CallFrame *frame) -> EncodedJSValue {
            return call_native(gg, frame, frame->thisValue(), len, fn, dfn, magic, const_cast<mjs_val *>(d.data()));
        },
        NoIntrinsic, ctor);
    if (ndata > 0) {
        std::vector<JSValue> vals;
        for (int i = 0; i < ndata; i++)
            vals.push_back(J(data[i]));
        JSArray *arr = constructArray(g, static_cast<ArrayAllocationProfile *>(nullptr), vals.data(), (unsigned)ndata);
        f->putDirect(vm, data_key(vm), arr,
                     static_cast<unsigned>(PropertyAttribute::DontEnum | PropertyAttribute::ReadOnly | PropertyAttribute::DontDelete));
    }
    return f;
}

extern "C" mjs_val mjs_new_function(mjs_ctx *ctx, mjs_fn *fn, const char *name, int length)
{
    JSGlobalObject *g = G(ctx);
    JSLockHolder lock(g->vm());
    return V(make_function(g, fn, nullptr, name, length, 0, 0, nullptr));
}

extern "C" mjs_val mjs_new_function_data(mjs_ctx *ctx, mjs_fn_data *fn, const char *name, int length, int magic,
                                         int ndata, mjs_val *data)
{
    JSGlobalObject *g = G(ctx);
    JSLockHolder lock(g->vm());
    return V(make_function(g, nullptr, fn, name, length, magic, ndata, data));
}

// ------------------------------------------------------------------ classes
namespace {
class MvmzObject final : public JSDestructibleObject {
public:
    using Base = JSDestructibleObject;
    template<typename CellType, SubspaceAccess>
    static CompleteSubspace *subspaceFor(VM &vm) { return &vm.destructibleObjectSpace(); }
    static Structure *createStructure(VM &vm, JSGlobalObject *g, JSValue proto)
    {
        return Structure::create(vm, g, proto, TypeInfo(ObjectType, StructureFlags), info());
    }
    static MvmzObject *create(VM &vm, Structure *s, uint32_t cls, void *priv)
    {
        auto *o = new (NotNull, allocateCell<MvmzObject>(vm)) MvmzObject(vm, s, cls, priv);
        o->finishCreation(vm);
        return o;
    }
    static void destroy(JSCell *cell) { static_cast<MvmzObject *>(cell)->~MvmzObject(); }
    ~MvmzObject();
    DECLARE_INFO;
    DECLARE_VISIT_CHILDREN;

    uint32_t m_class;
    void *m_priv;
    std::atomic<size_t> m_extra {0};   // native bytes held (mjs_set_extra_memory); read by marking threads

private:
    MvmzObject(VM &vm, Structure *s, uint32_t cls, void *priv) : Base(vm, s), m_class(cls), m_priv(priv) {}
};
}   // namespace
const ClassInfo MvmzObject::s_info = {"Object"_s, &Base::s_info, nullptr, nullptr, CREATE_METHOD_TABLE(MvmzObject)};

// what a class's mark callback gets: appends a value to the visitor that marks the object
struct mjs_mark_func {
    void (*append)(void *visitor, JSValue v);
    void *visitor;
};
template<typename Visitor>
static void append_value(void *visitor, JSValue v)
{
    static_cast<Visitor *>(visitor)->appendUnbarriered(v);
}

static mjs_marker *class_marker(uint32_t cls);

template<typename Visitor>
void MvmzObject::visitChildrenImpl(JSCell *cell, Visitor &visitor)
{
    auto *o = static_cast<MvmzObject *>(cell);
    Base::visitChildren(o, visitor);
    if (size_t x = o->m_extra.load(std::memory_order_relaxed))
        visitor.reportExtraMemoryVisited(x);
    // may run on a marking thread while the game thread runs: the marker only reads the slots
    if (o->m_priv)
        if (mjs_marker *mark = class_marker(o->m_class)) {
            mjs_mark_func mf {append_value<Visitor>, &visitor};
            mark(nullptr, o->m_priv, &mf);
        }
}
DEFINE_VISIT_CHILDREN(MvmzObject);

#define MAX_CLASSES 64
static struct {
    const char *name;
    mjs_finalizer *fin;
    mjs_marker *mark;   // reports the object's owned references (mjs_ref_mark)
    // per JS context (set again when the class is registered for a new one); protected
    JSObject *proto;
    Structure *structure;
    JSObject *ctor;
    mjs_fn *ctor_fn;
    unsigned ctor_length;
} g_classes[MAX_CLASSES];
static uint32_t g_nclasses = 1;   // 0 = not registered

MvmzObject::~MvmzObject()
{
    if (m_class < MAX_CLASSES && g_classes[m_class].fin)
        g_classes[m_class].fin(nullptr, m_priv);
}

extern "C" int mjs_class_register(mjs_ctx *ctx, mjs_class_id *id, const char *name, mjs_finalizer *fin, mjs_marker *mark)
{
    (void)ctx;
    if (!*id) {
        if (g_nclasses >= MAX_CLASSES)
            return -1;
        *id = g_nclasses++;
    }
    auto &c = g_classes[*id];
    c.name = name;
    c.fin = fin;
    c.mark = mark;
    c.proto = nullptr;   // the previous context's are forgotten, not released (its VM may be gone)
    c.structure = nullptr;
    c.ctor = nullptr;
    c.ctor_fn = nullptr;
    return 0;
}

static JSC_DECLARE_HOST_FUNCTION(construct_class);
JSC_DEFINE_HOST_FUNCTION(construct_class, (JSGlobalObject * g, CallFrame *frame))
{
    JSObject *callee = frame->jsCallee();
    for (uint32_t i = 1; i < g_nclasses; i++)
        if (g_classes[i].ctor == callee && g_classes[i].ctor_fn)   // the ctor gets new.target as this
            return call_native(g, frame, frame->newTarget(), g_classes[i].ctor_length, g_classes[i].ctor_fn, nullptr, 0,
                               nullptr);
    VM &vm = g->vm();
    auto scope = DECLARE_THROW_SCOPE(vm);
    return throwVMTypeError(g, scope, "Illegal constructor"_s);
}

extern "C" mjs_val mjs_define_class(mjs_ctx *ctx, const char *name, mjs_class_id id, mjs_fn *ctor, int ctor_length,
                                    const mjs_fn_entry *methods, int nmethods, const mjs_fn_entry *getters, int ngetters)
{
    JSGlobalObject *g = G(ctx);
    VM &vm = g->vm();
    JSLockHolder lock(vm);
    auto &c = g_classes[id];
    JSObject *proto = constructEmptyObject(g);
    for (int i = 0; i < nmethods; i++)
        proto->putDirect(vm, Identifier::fromString(vm, String::fromUTF8(methods[i].name)),
                         make_function(g, methods[i].fn, nullptr, methods[i].name, methods[i].length, 0, 0, nullptr),
                         static_cast<unsigned>(PropertyAttribute::DontEnum));
    for (int i = 0; i < ngetters; i++) {
        JSObject *getter = make_function(g, getters[i].fn, nullptr, getters[i].name, 0, 0, 0, nullptr);
        proto->putDirectAccessor(g, Identifier::fromString(vm, String::fromUTF8(getters[i].name)),
                                 GetterSetter::create(vm, g, getter, nullptr),
                                 PropertyAttribute::Accessor | PropertyAttribute::DontEnum);
    }
    JSObject *fn = make_function(g, ctor, nullptr, name, ctor_length, 0, 0, nullptr, construct_class);
    fn->putDirect(vm, vm.propertyNames->prototype, proto,
                  PropertyAttribute::DontEnum | PropertyAttribute::DontDelete | PropertyAttribute::ReadOnly);
    proto->putDirect(vm, vm.propertyNames->constructor, fn, static_cast<unsigned>(PropertyAttribute::DontEnum));
    c.proto = proto;
    c.structure = MvmzObject::createStructure(vm, g, proto);
    c.ctor = fn;
    c.ctor_fn = ctor;
    c.ctor_length = ctor_length > 0 ? (unsigned)ctor_length : 0;
    vm.heap.protect(proto);
    vm.heap.protect(c.structure);
    JSStringRef s = JSStringCreateWithUTF8CString(name);
    JSObjectSetProperty(R(ctx), JSContextGetGlobalObject(R(ctx)), s, toRef(fn), kJSPropertyAttributeDontEnum, nullptr);
    JSStringRelease(s);
    return V(proto);
}

extern "C" mjs_val mjs_new_object_class(mjs_ctx *ctx, mjs_class_id id, void *opaque)
{
    JSGlobalObject *g = G(ctx);
    VM &vm = g->vm();
    auto &c = g_classes[id];
    if (!c.structure) {   // a class without mjs_define_class
        c.structure = MvmzObject::createStructure(vm, g, g->objectPrototype());
        vm.heap.protect(c.structure);
    }
    return V(MvmzObject::create(vm, c.structure, id, opaque));
}

extern "C" mjs_val mjs_new_object_proto_class(mjs_ctx *ctx, mjs_val proto, mjs_class_id id, void *opaque)
{
    JSGlobalObject *g = G(ctx);
    VM &vm = g->vm();
    auto &c = g_classes[id];
    JSValue p = J(proto);
    if (c.structure && p == JSValue(c.proto))
        return mjs_new_object_class(ctx, id, opaque);
    Structure *s = MvmzObject::createStructure(vm, g, p.isObject() ? p : JSValue(g->objectPrototype()));
    return V(MvmzObject::create(vm, s, id, opaque));
}

static inline MvmzObject *as_ours(mjs_val v)
{
    JSValue j = J(v);
    if (!j.isCell())
        return nullptr;
    return dynamicDowncast<MvmzObject>(j.asCell());
}

extern "C" void *mjs_get_opaque(mjs_val v, mjs_class_id id)
{
    MvmzObject *o = as_ours(v);
    return o && o->m_class == id ? o->m_priv : nullptr;
}

extern "C" void mjs_set_extra_memory(mjs_ctx *ctx, mjs_val v, size_t bytes)
{
    // Off unless MVMZ_JSC_EXTRA_MEMORY=1. Run I (docs/JSC-STUDY.md §14.5): JSC counts reported
    // memory as heap size, and most of it (textures in use) stays alive, so each full collection
    // set a larger budget and dead images in ArrayBuffers waited longer: mapped peak 1186 MB with
    // it, 930 MB without. Dead textures are collected by the runtime's texture budget instead.
    static int off = -1;
    if (off < 0) {
        const char *e = getenv("MVMZ_JSC_EXTRA_MEMORY");
        off = !(e && !strcmp(e, "1"));
    }
    MvmzObject *o = as_ours(v);
    if (!o || off)
        return;
    size_t old = o->m_extra.exchange(bytes, std::memory_order_relaxed);
    if (bytes > old)
        G(ctx)->vm().heap.reportExtraMemoryAllocated(o, bytes - old);
}

extern "C" void *mjs_get_opaque2(mjs_ctx *ctx, mjs_val v, mjs_class_id id)
{
    MvmzObject *o = as_ours(v);
    if (o && o->m_class == id)
        return o->m_priv;
    char msg[128];
    snprintf(msg, sizeof msg, "%s expected", id < MAX_CLASSES && g_classes[id].name ? g_classes[id].name : "object");
    mjs_throw_type_error(ctx, msg);
    return nullptr;
}

// ------------------------------------------------------------------ values
extern "C" int mjs_jsc_is_object(mjs_val v) { return J(v).isObject(); }

extern "C" double mjs_jsc_to_number_slow(mjs_ctx *ctx, mjs_val v, int *failed)
{
    JSValueRef exc = nullptr;
    double d = JSValueToNumber(R(ctx), reinterpret_cast<JSValueRef>(v), &exc);
    if (exc) {
        set_pending(exc);
        *failed = 1;
        return 0;
    }
    return d;
}

extern "C" int mjs_jsc_to_bool_slow(mjs_ctx *ctx, mjs_val v)
{
    return JSValueToBoolean(R(ctx), reinterpret_cast<JSValueRef>(v));
}

extern "C" void mjs_jsc_ref_set(mjs_ctx *ctx, mjs_val owner, mjs_ref *slot, mjs_val v)
{
    VM &vm = G(ctx)->vm();
    JSValue old = J(*slot), nv = J(v);
    MvmzObject *own = as_ours(owner);
    if (own && class_marker(own->m_class)) {   // traced: the owner's class marks the slot
        __atomic_store_n(slot, nv.isObject() ? v : MJS_NULL, __ATOMIC_RELEASE);
        if (nv.isObject())
            vm.writeBarrier(own, nv);
        return;
    }
    if (nv.isObject()) {
        vm.heap.protect(nv);
        *slot = v;
    } else
        *slot = MJS_NULL;
    if (old.isCell())
        vm.heap.unprotect(old);
}

extern "C" void mjs_jsc_ref_clear(mjs_ctx *ctx, mjs_ref *slot)
{
    JSValue old = J(*slot);
    *slot = MJS_NULL;
    if (old.isCell())
        G(ctx)->vm().heap.unprotect(old);
}

extern "C" void mjs_ref_mark(mjs_rt *rt, mjs_ref *slot, mjs_mark_func *mf)
{
    (void)rt;
    JSValue v = J(__atomic_load_n(slot, __ATOMIC_ACQUIRE));
    if (v.isCell())
        mf->append(mf->visitor, v);
}

static mjs_marker *class_marker(uint32_t cls) { return cls < MAX_CLASSES ? g_classes[cls].mark : nullptr; }

extern "C" mjs_val mjs_keep(mjs_ctx *ctx, mjs_val v)
{
    JSValue j = J(v);
    if (j.isCell())
        G(ctx)->vm().heap.protect(j);
    return v;
}

extern "C" void mjs_unkeep(mjs_ctx *ctx, mjs_val v)
{
    JSValue j = J(v);
    if (j.isCell())
        G(ctx)->vm().heap.unprotect(j);
}

// JSC runs all pending microtasks in one drain; one that throws is reported by JSC itself (the
// global object's uncaught-exception report), not left pending
extern "C" int mjs_run_pending_job(mjs_ctx *ctx)
{
    G(ctx)->vm().drainMicrotasks();
    return 0;
}

extern "C" mjs_val mjs_new_string(mjs_ctx *ctx, const char *s)
{
    JSStringRef str = JSStringCreateWithUTF8CString(s);
    JSValueRef r = JSValueMakeString(R(ctx), str);
    JSStringRelease(str);
    return reinterpret_cast<mjs_val>(r);
}

extern "C" mjs_val mjs_new_string_len(mjs_ctx *ctx, const char *s, size_t len)
{
    JSGlobalObject *g = G(ctx);
    // invalid UTF-8 (a file read as text) becomes U+FFFD, as a browser decodes it
    String str = String::fromUTF8ReplacingInvalidSequences(std::span<const char8_t>(reinterpret_cast<const char8_t *>(s), len));
    return V(jsString(g->vm(), str));
}

extern "C" uint16_t *mjs_to_utf16(mjs_ctx *ctx, mjs_val v, size_t *n)
{
    JSValueRef exc = nullptr;
    JSStringRef s = JSValueToStringCopy(R(ctx), reinterpret_cast<JSValueRef>(v), &exc);
    if (!s) {
        if (exc)
            set_pending(exc);
        return nullptr;
    }
    size_t len = JSStringGetLength(s);
    uint16_t *u = static_cast<uint16_t *>(malloc((len + 1) * sizeof *u));
    if (u)
        memcpy(u, JSStringGetCharactersPtr(s), len * sizeof *u);
    else
        mjs_throw_out_of_memory(ctx);
    JSStringRelease(s);
    *n = len;
    return u;
}

extern "C" mjs_val mjs_new_error(mjs_ctx *ctx)
{
    return V(createError(G(ctx), String()));
}

extern "C" mjs_val mjs_throw(mjs_ctx *ctx, mjs_val v)
{
    (void)ctx;
    g_pending = JSValue::encode(J(v));
    return MJS_EXCEPTION;
}

extern "C" uint8_t *mjs_get_array_buffer(mjs_ctx *ctx, size_t *len, mjs_val v)
{
    JSValue j = J(v);
    if (j.isCell())
        if (auto *ab = dynamicDowncast<JSArrayBuffer>(j.asCell()))
            if (ArrayBuffer *b = ab->impl(); b && !b->isDetached()) {
                static uint8_t empty;   // NULL is the error: an empty buffer gets a valid pointer
                *len = b->byteLength();
                return b->data() ? static_cast<uint8_t *>(b->data()) : &empty;
            }
    mjs_throw_type_error(ctx, "ArrayBuffer expected");
    return nullptr;
}

extern "C" const char *mjs_to_cstring_len(mjs_ctx *ctx, size_t *len, mjs_val v)
{
    JSValueRef exc = nullptr;
    JSStringRef s = JSValueToStringCopy(R(ctx), reinterpret_cast<JSValueRef>(v), &exc);
    if (!s) {
        if (exc)
            set_pending(exc);
        return nullptr;
    }
    size_t cap = JSStringGetMaximumUTF8CStringSize(s);
    char *out = static_cast<char *>(malloc(cap));
    size_t n = out ? JSStringGetUTF8CString(s, out, cap) : 0;   // counts the terminating NUL
    JSStringRelease(s);
    if (len)
        *len = n ? n - 1 : 0;
    return out;
}

extern "C" void mjs_free_cstring(mjs_ctx *ctx, const char *s)
{
    (void)ctx;
    free(const_cast<char *>(s));
}

// ------------------------------------------------------------------ objects and properties
static JSObjectRef to_object(mjs_ctx *ctx, mjs_val o)
{
    JSValueRef exc = nullptr;
    JSObjectRef r = JSValueToObject(R(ctx), reinterpret_cast<JSValueRef>(o), &exc);
    if (exc)
        set_pending(exc);
    return r;
}

extern "C" mjs_val mjs_get_global(mjs_ctx *ctx) { return reinterpret_cast<mjs_val>(JSContextGetGlobalObject(R(ctx))); }
extern "C" mjs_val mjs_new_object(mjs_ctx *ctx) { return reinterpret_cast<mjs_val>(JSObjectMake(R(ctx), nullptr, nullptr)); }
extern "C" mjs_val mjs_new_array(mjs_ctx *ctx)
{
    JSValueRef exc = nullptr;
    JSObjectRef a = JSObjectMakeArray(R(ctx), 0, nullptr, &exc);
    if (exc)
        set_pending(exc);
    return reinterpret_cast<mjs_val>(a);
}

extern "C" mjs_val mjs_get_property_str(mjs_ctx *ctx, mjs_val o, const char *name)
{
    JSObjectRef obj = to_object(ctx, o);
    if (!obj)
        return MJS_EXCEPTION;
    JSStringRef s = JSStringCreateWithUTF8CString(name);
    JSValueRef exc = nullptr;
    JSValueRef r = JSObjectGetProperty(R(ctx), obj, s, &exc);
    JSStringRelease(s);
    if (exc) {
        set_pending(exc);
        return MJS_EXCEPTION;
    }
    return reinterpret_cast<mjs_val>(r);
}

static int set_prop(mjs_ctx *ctx, mjs_val o, const char *name, mjs_val v, JSPropertyAttributes attrs)
{
    JSObjectRef obj = to_object(ctx, o);
    if (!obj)
        return -1;
    JSStringRef s = JSStringCreateWithUTF8CString(name);
    JSValueRef exc = nullptr;
    JSObjectSetProperty(R(ctx), obj, s, reinterpret_cast<JSValueRef>(v), attrs, &exc);
    JSStringRelease(s);
    if (exc) {
        set_pending(exc);
        return -1;
    }
    return 1;
}

extern "C" int mjs_set_property_str(mjs_ctx *ctx, mjs_val o, const char *name, mjs_val v)
{
    return set_prop(ctx, o, name, v, kJSPropertyAttributeNone);
}

extern "C" int mjs_define_property_value_str(mjs_ctx *ctx, mjs_val o, const char *name, mjs_val v)
{
    return set_prop(ctx, o, name, v, kJSPropertyAttributeReadOnly | kJSPropertyAttributeDontDelete);
}

extern "C" mjs_val mjs_get_property_uint32(mjs_ctx *ctx, mjs_val o, uint32_t i)
{
    JSObjectRef obj = to_object(ctx, o);
    if (!obj)
        return MJS_EXCEPTION;
    JSValueRef exc = nullptr;
    JSValueRef r = JSObjectGetPropertyAtIndex(R(ctx), obj, i, &exc);
    if (exc) {
        set_pending(exc);
        return MJS_EXCEPTION;
    }
    return reinterpret_cast<mjs_val>(r);
}

extern "C" int mjs_set_property_uint32(mjs_ctx *ctx, mjs_val o, uint32_t i, mjs_val v)
{
    JSObjectRef obj = to_object(ctx, o);
    if (!obj)
        return -1;
    JSValueRef exc = nullptr;
    JSObjectSetPropertyAtIndex(R(ctx), obj, i, reinterpret_cast<JSValueRef>(v), &exc);
    if (exc) {
        set_pending(exc);
        return -1;
    }
    return 1;
}

extern "C" int mjs_get_length(mjs_ctx *ctx, mjs_val o, int64_t *n)
{
    mjs_val l = mjs_get_property_str(ctx, o, "length");
    if (mjs_is_exception(l))
        return -1;
    double d;
    if (mjs_to_float64(ctx, &d, l))
        return -1;
    *n = d != d || d < 0 ? 0 : d > 9007199254740991.0 ? 9007199254740991LL : (int64_t)d;
    return 0;
}

extern "C" mjs_val mjs_call(mjs_ctx *ctx, mjs_val fn, mjs_val this_val, int argc, mjs_val *argv)
{
    JSObjectRef f = to_object(ctx, fn);
    if (!f)
        return MJS_EXCEPTION;
    JSValueRef exc = nullptr;
    JSObjectRef self = J(this_val).isObject() ? (JSObjectRef)this_val : nullptr;
    JSValueRef r = JSObjectCallAsFunction(R(ctx), f, self, (size_t)argc, reinterpret_cast<const JSValueRef *>(argv), &exc);
    if (exc) {
        set_pending(exc);
        return MJS_EXCEPTION;
    }
    return reinterpret_cast<mjs_val>(r);
}

// ------------------------------------------------------------------ typed arrays
extern "C" int mjs_typed_array_type(mjs_val v)
{
    JSValue j = J(v);
    if (!j.isCell() || !isTypedArrayType(j.asCell()->type()))
        return -1;
    switch (typedArrayType(j.asCell()->type())) {
    case TypeInt8: return MJS_TA_INT8;
    case TypeUint8: return MJS_TA_UINT8;
    case TypeUint8Clamped: return MJS_TA_UINT8C;
    case TypeInt16: return MJS_TA_INT16;
    case TypeUint16: return MJS_TA_UINT16;
    case TypeInt32: return MJS_TA_INT32;
    case TypeUint32: return MJS_TA_UINT32;
    case TypeFloat16: return MJS_TA_FLOAT16;
    case TypeFloat32: return MJS_TA_FLOAT32;
    case TypeFloat64: return MJS_TA_FLOAT64;
    case TypeBigInt64: return MJS_TA_BIG_INT64;
    case TypeBigUint64: return MJS_TA_BIG_UINT64;
    default: return -1;
    }
}

extern "C" int mjs_get_bytes(mjs_ctx *ctx, mjs_val v, uint8_t **p, size_t *len)
{
    (void)ctx;
    JSValue j = J(v);
    if (!j.isCell())
        return -1;
    if (auto *ab = dynamicDowncast<JSArrayBuffer>(j.asCell())) {
        ArrayBuffer *b = ab->impl();
        if (!b || b->isDetached())
            return -1;
        *p = static_cast<uint8_t *>(b->data());
        *len = b->byteLength();
        return 0;
    }
    if (auto *view = dynamicDowncast<JSArrayBufferView>(j.asCell())) {
        if (view->isDetached())
            return -1;
        *p = static_cast<uint8_t *>(view->vector());
        *len = view->byteLength();
        return *p || !*len ? 0 : -1;
    }
    return -1;
}

extern "C" int mjs_get_bytes_kept(mjs_ctx *ctx, mjs_val v, uint8_t **p, size_t *len)
{
    JSValue j = J(v);
    if (j.isCell())
        if (auto *view = dynamicDowncast<JSArrayBufferView>(j.asCell()))
            if (!view->isDetached())
                view->possiblySharedBuffer();   // its bytes in an ArrayBuffer from now on: they stay put
    return mjs_get_bytes(ctx, v, p, len);
}

static int ta_kind(int type, JSTypedArrayType *t, size_t *esize)
{
    switch (type) {
    case MJS_TA_INT32: *t = kJSTypedArrayTypeInt32Array; *esize = 4; return 0;
    case MJS_TA_UINT32: *t = kJSTypedArrayTypeUint32Array; *esize = 4; return 0;
    case MJS_TA_FLOAT32: *t = kJSTypedArrayTypeFloat32Array; *esize = 4; return 0;
    case MJS_TA_UINT8: *t = kJSTypedArrayTypeUint8Array; *esize = 1; return 0;
    case MJS_TA_UINT8C: *t = kJSTypedArrayTypeUint8ClampedArray; *esize = 1; return 0;
    case MJS_TA_INT8: *t = kJSTypedArrayTypeInt8Array; *esize = 1; return 0;
    case MJS_TA_INT16: *t = kJSTypedArrayTypeInt16Array; *esize = 2; return 0;
    case MJS_TA_UINT16: *t = kJSTypedArrayTypeUint16Array; *esize = 2; return 0;
    case MJS_TA_FLOAT64: *t = kJSTypedArrayTypeFloat64Array; *esize = 8; return 0;
    default: return -1;
    }
}

extern "C" mjs_val mjs_new_typed_array_over(mjs_ctx *ctx, mjs_val buffer, int type)
{
    JSTypedArrayType t;
    size_t esize;
    if (ta_kind(type, &t, &esize) || !J(buffer).isObject())
        return mjs_throw_type_error(ctx, "typed array kind not supported");
    JSValueRef exc = nullptr;
    JSObjectRef a = JSObjectMakeTypedArrayWithArrayBuffer(R(ctx), t, (JSObjectRef)reinterpret_cast<JSValueRef>(buffer), &exc);
    if (!a) {
        if (exc)
            set_pending(exc);
        return MJS_EXCEPTION;
    }
    return reinterpret_cast<mjs_val>(a);
}

extern "C" int mjs_is_error(mjs_ctx *ctx, mjs_val v)
{
    JSValue j = J(v);
    return j.isCell() && dynamicDowncast<ErrorInstance>(j.asCell()) != nullptr;
}

extern "C" int mjs_is_function(mjs_ctx *ctx, mjs_val v)
{
    JSValue j = J(v);
    return j.isObject() && j.isCallable();
}

extern "C" mjs_val mjs_new_typed_array_copy(mjs_ctx *ctx, int type, const void *data, size_t bytes)
{
    JSTypedArrayType t;
    size_t esize;
    if (ta_kind(type, &t, &esize))
        return mjs_throw_type_error(ctx, "typed array kind not supported");
    JSValueRef exc = nullptr;
    JSObjectRef a = JSObjectMakeTypedArray(R(ctx), t, bytes / esize, &exc);
    if (!a) {
        if (exc)
            set_pending(exc);
        return MJS_EXCEPTION;
    }
    uint8_t *p;
    size_t n;
    if (!mjs_get_bytes(ctx, reinterpret_cast<mjs_val>(a), &p, &n) && n)
        memcpy(p, data, n < bytes ? n : bytes);
    return reinterpret_cast<mjs_val>(a);
}

static void free_bytes(void *bytes, void *ctx)
{
    (void)ctx;
    free(bytes);
}

extern "C" mjs_val mjs_new_array_buffer_malloced(mjs_ctx *ctx, void *data, size_t len)
{
    JSValueRef exc = nullptr;
    JSObjectRef a = JSObjectMakeArrayBufferWithBytesNoCopy(R(ctx), data, len, free_bytes, nullptr, &exc);
    if (!a) {
        // not freed here: JSC's ArrayBuffer::createFromBytes takes the bytes (and free_bytes) before
        // anything can throw (API/JSTypedArray.cpp), so a failure still frees them, once, through it
        if (exc)
            set_pending(exc);
        return MJS_EXCEPTION;
    }
    return reinterpret_cast<mjs_val>(a);
}

extern "C" mjs_val mjs_new_array_buffer(mjs_ctx *ctx, size_t len)
{
    JSGlobalObject *g = G(ctx);
    RefPtr<ArrayBuffer> b = ArrayBuffer::tryCreate(len, 1);   // zero-filled
    if (!b)
        return mjs_throw_out_of_memory(ctx);
    return V(JSArrayBuffer::create(g->vm(), g->arrayBufferStructure(ArrayBufferSharingMode::Default), b.releaseNonNull()));
}

extern "C" mjs_val mjs_new_array_buffer_copy(mjs_ctx *ctx, const void *data, size_t len)
{
    mjs_val r = mjs_new_array_buffer(ctx, len);
    uint8_t *p;
    size_t n;
    if (!mjs_is_exception(r) && len && !mjs_get_bytes(ctx, r, &p, &n))
        memcpy(p, data, len);
    return r;
}

// ------------------------------------------------------------------ the engine
// The RAM size JSC sizes its heap for (JSC_forceRAMSize, else the system's figure), in MB
extern "C" double mjs_jsc_ram_mb(void)
{
    const char *force = getenv("JSC_forceRAMSize");
    return (force && atof(force) > 0 ? atof(force) : static_cast<double>(WTF::ramSize())) / 1048576.0;
}

extern "C" unsigned long long mjs_jsc_system_ram(void) { return WTF::ramSize(); }

// Our defaults for JSC's options (JSC_<name>; JSC reads them once, when it initializes), each only
// if the environment does not set it:
// - the executable pool is one reservation that counts against the PS4 process's mapping budget:
//   1 GB by default on x86_64, 96 MB here (docs/JSC-STUDY.md §14.2: run G used 12 MB)
// - the heap is sized for 512 MB of RAM (run M, §14.7: with the malloc budget and idle work in
//   runtime.c, ~120 MB less mapped on mz-visu, frame times unchanged)
static void jsc_default_options(void)
{
    setenv("JSC_jitMemoryReservationSize", "100663296", 0);
    setenv("JSC_forceRAMSize", "536870912", 0);
}

// Initializes JSC (its options, the JIT's executable pool) and says whether its JIT is on. JSC
// turns the JIT off when it cannot reserve executable memory; it then interprets, slower than
// QuickJS, so the launcher runs QuickJS instead (src/js/engine.h).
extern "C" int mjs_jsc_jit_available(void)
{
    jsc_default_options();
    JSC::initialize();
    return JSC::Options::useJIT() ? 1 : 0;
}

extern "C" mjs_ctx *mjs_new_engine(void)
{
    jsc_default_options();
    JSGlobalContextRef c = JSGlobalContextCreate(nullptr);
    // the heap grows 2x per collection while under 25 % of this, 1.5x under 50 %, then 1.24x, and
    // collects hard above 80 % (Heap.cpp); JSC_forceRAMSize replaces it
    const char *force = getenv("JSC_forceRAMSize");
    mvmz_log("jsc: JIT pool %.0f MB, heap sized for %.0f MB of RAM%s%s", atof(getenv("JSC_jitMemoryReservationSize")) / 1048576.0,
             (force && atof(force) > 0 ? atof(force) : static_cast<double>(WTF::ramSize())) / 1048576.0,
             force && atof(force) > 0 ? " (JSC_forceRAMSize; the system reports " : "",
             force && atof(force) > 0 ? (std::to_string(WTF::ramSize() >> 20) + " MB)").c_str() : "");
    return reinterpret_cast<mjs_ctx *>(c);
}

extern "C" void mjs_free_engine(mjs_ctx *ctx)
{
    JSGlobalContextRelease(reinterpret_cast<JSGlobalContextRef>(ctx));
}

extern "C" const char *mjs_engine_name(void)
{
    return "JavaScriptCore (WebKitGTK 2.54.4)";
}

static int64_t (*g_date_now)(void);

static double date_now_hook() { return static_cast<double>(g_date_now()); }

extern "C" void mjs_set_date_now(int64_t (*fn)(void))
{
    g_date_now = fn;
    WTF::jsCurrentTimeHook = fn ? date_now_hook : nullptr;   // patches/webkit/0007
}

extern "C" mjs_val mjs_eval(mjs_ctx *ctx, const char *src, size_t len, const char *name)
{
    auto code = String::fromUTF8ReplacingInvalidSequences(std::span(reinterpret_cast<const char8_t *>(src), len));
    RefPtr<OpaqueJSString> script = OpaqueJSString::tryCreate(code);
    JSStringRef url = JSStringCreateWithUTF8CString(name ? name : "");
    JSValueRef exc = nullptr;
    JSValueRef r = JSEvaluateScript(R(ctx), script.get(), nullptr, url, 1, &exc);
    JSStringRelease(url);
    if (!r) {
        set_pending(exc);
        return MJS_EXCEPTION;
    }
    return reinterpret_cast<mjs_val>(r);
}

extern "C" int mjs_eval_script(mjs_ctx *ctx, const char *src, size_t len, const char *name, double *compile_ms)
{
    if (compile_ms)
        *compile_ms = -1;   // JSC parses functions when first called: no separate compile step
    return mjs_eval(ctx, src, len, name) == MJS_EXCEPTION ? -1 : 0;
}

extern "C" void mjs_enter(mjs_ctx *ctx) { G(ctx)->vm().apiLock().lock(); }
extern "C" void mjs_leave(mjs_ctx *ctx) { G(ctx)->vm().apiLock().unlock(); }

extern "C" void mjs_run_gc(mjs_ctx *ctx)
{
    VM &vm = G(ctx)->vm();
    JSLockHolder lock(vm);
    vm.heap.collectNow(Sync, CollectionScope::Full);
}

// JSC's idle-time work (what WebKit runs between frames): an eden or full collection if JSC
// estimates it fits before the deadline, then sweeping until it. Sweeping is what destroys dead
// cells and frees their malloc'd memory; nothing else runs JSC's incremental sweeper here (its
// timer needs a run loop that our runtime does not turn).
extern "C" void mjs_jsc_idle(mjs_ctx *ctx, double ms)
{
    VM &vm = G(ctx)->vm();
    vm.performOpportunisticallyScheduledTasks(ApproximateTime::now() + Seconds::fromMilliseconds(ms), {});
}

// A full collection that runs concurrently with the game thread (JSC's collector thread); returns
// at once. For memory JSC does not count (the runtime's malloc budget, runtime.c).
extern "C" void mjs_jsc_collect_async(mjs_ctx *ctx)
{
    VM &vm = G(ctx)->vm();
    JSLockHolder lock(vm);
    vm.heap.collectAsync(CollectionScope::Full);
}

extern "C" size_t mjs_heap_bytes(mjs_ctx *ctx)
{
    VM &vm = G(ctx)->vm();
    JSLockHolder lock(vm);
    return vm.heap.size();
}

extern "C" size_t mjs_jsc_protected_count(mjs_ctx *ctx)
{
    VM &vm = G(ctx)->vm();
    JSLockHolder lock(vm);
    return vm.heap.protectedObjectCount();
}

extern "C" size_t mjs_heap_extra_bytes(mjs_ctx *ctx)
{
    VM &vm = G(ctx)->vm();
    JSLockHolder lock(vm);
    return vm.heap.extraMemorySize();
}

static mjs_rejection_fn *g_rejection_fn;

// JSC calls it with (promise, reason) for each promise still unhandled once the microtask queue
// is empty (VM::didExhaustMicrotaskQueue)
static mjs_val unhandled_rejection(mjs_ctx *ctx, mjs_val this_val, int argc, mjs_val *argv)
{
    (void)this_val;
    if (g_rejection_fn && argc >= 2)
        g_rejection_fn(ctx, argv[0], argv[1], 0);
    return MJS_UNDEFINED;
}

extern "C" void mjs_set_rejection_tracker(mjs_ctx *ctx, mjs_rejection_fn *fn)
{
    g_rejection_fn = fn;
    if (!fn)
        return;
    mjs_val f = mjs_new_function(ctx, unhandled_rejection, "unhandledRejection", 2);
    JSValueRef exc = nullptr;
    // the global object keeps the function
    JSGlobalContextSetUnhandledRejectionCallback(reinterpret_cast<JSGlobalContextRef>(ctx),
                                                 reinterpret_cast<JSObjectRef>(const_cast<OpaqueJSValue *>(f)), &exc);
}

