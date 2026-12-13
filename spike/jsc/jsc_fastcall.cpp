// JSC trial, milestone 2 (docs/JSC-STUDY.md §14): native functions without the C API's callback
// path. JSObjectMakeFunctionWithCallback's functions drop JSC's lock around every call, and each
// API call inside takes it again. This makes a JSNativeStdFunction (JSC's C++ API) that calls the
// same C callback signature with the lock held and the arguments read straight from the call
// frame (padded with undefined up to `length`, as QuickJS does). Measured by callbench.c.
//
// SPDX-License-Identifier: GPL-3.0-or-later
#include "cmakeconfig.h"

#include <JavaScriptCore/APICast.h>
#include <JavaScriptCore/CallFrameInlines.h>
#include <JavaScriptCore/JSCInlines.h>
#include <JavaScriptCore/JSNativeStdFunction.h>
#include <JavaScriptCore/ThrowScope.h>

using namespace JSC;

extern "C" {
typedef JSValueRef (*mvmz_jsc_cfn)(JSContextRef ctx, JSObjectRef function, JSObjectRef thisObject, size_t argc,
                                   const JSValueRef argv[], JSValueRef *exception);

JSObjectRef mvmz_jsc_fast_function(JSContextRef ctx, const char *name, unsigned length, mvmz_jsc_cfn fn)
{
    JSGlobalObject *global = toJS(ctx);
    VM &vm = global->vm();
    JSLockHolder lock(vm);
    auto *f = JSNativeStdFunction::create(
        vm, global, length, String::fromUTF8(name), [fn, length](JSGlobalObject *g, CallFrame *frame) -> EncodedJSValue {
            VM &vm = g->vm();
            auto scope = DECLARE_THROW_SCOPE(vm);
            size_t argc = frame->argumentCount();
            const JSValueRef *argv = reinterpret_cast<const JSValueRef *>(frame->addressOfArgumentsStart());
            JSValueRef padded[8];
            if (argc < length && length <= 8) {   // missing arguments read as undefined
                for (size_t i = 0; i < length; i++)
                    padded[i] = i < argc ? argv[i] : toRef(vm, jsUndefined());
                argv = padded;
                argc = length;
            }
            JSValue thisValue = frame->thisValue();
            JSObjectRef thisRef = thisValue.isObject() ? toRef(asObject(thisValue)) : nullptr;
            JSValueRef exc = nullptr;
            JSValueRef r = fn(toRef(g), toRef(frame->jsCallee()), thisRef, argc, argv, &exc);
            if (exc) {
                throwException(g, scope, toJS(g, exc));
                return encodedJSValue();
            }
            return JSValue::encode(r ? toJS(g, r) : jsUndefined());
        });
    return toRef(f);
}
}
