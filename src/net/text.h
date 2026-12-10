#pragma once
#include "quickjs.h"

// utf8Decode(ArrayBuffer, offset, length, keepBOM) -> string
// utf16leDecode(ArrayBuffer, offset, length, keepBOM) -> string
// utf8Encode(string) -> ArrayBuffer
// TextDecoder/TextEncoder are built on these in the prelude (src/dom/net.js).
void mvmz_text_install(JSContext *ctx, JSValue host);
