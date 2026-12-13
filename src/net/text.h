#pragma once
#include "js/mvmz_js.h"
#ifdef MVMZ_JS_JSC   // the JSC copy links next to the QuickJS one (JSC trial)
#define mvmz_text_install mvmz_jsc_text_install
#endif

// utf8Decode(ArrayBuffer, offset, length, keepBOM) -> string
// utf16leDecode(ArrayBuffer, offset, length, keepBOM) -> string
// utf8Encode(string) -> ArrayBuffer
// TextDecoder/TextEncoder are built on these in the prelude (src/dom/net.js).
void mvmz_text_install(mjs_ctx *ctx, mjs_val host);
