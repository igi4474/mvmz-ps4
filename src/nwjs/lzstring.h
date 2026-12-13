#pragma once
#include "js/mvmz_js.h"
#ifdef MVMZ_JS_JSC   // the JSC copy links next to the QuickJS one (JSC trial)
#define mvmz_lzstring_install mvmz_jsc_lzstring_install
#endif

// Native LZString.compressToBase64 (lz-string 1.3.x, as MV ships it), output identical to the JS:
//   lzCompressToBase64(string) -> string
// The prelude puts it in place of the game's own when the game loads that version (boot.js).
void mvmz_lzstring_install(mjs_ctx *ctx, mjs_val host);
