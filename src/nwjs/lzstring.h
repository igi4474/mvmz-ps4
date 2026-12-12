#pragma once
#include "quickjs.h"

// Native LZString.compressToBase64 (lz-string 1.3.x, as MV ships it), output identical to the JS:
//   lzCompressToBase64(string) -> string
// The prelude puts it in place of the game's own when the game loads that version (boot.js).
void mvmz_lzstring_install(JSContext *ctx, JSValue host);
