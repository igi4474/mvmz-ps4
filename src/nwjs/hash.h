#pragma once
#include "js/mvmz_js.h"
#ifdef MVMZ_JS_JSC   // the JSC copy links next to the QuickJS one (JSC trial)
#define mvmz_hash_install mvmz_jsc_hash_install
#endif

// Native hashes for the NW.js `crypto` module (src/nwjs/nwjs.js):
//   hashDigest(name, ArrayBuffer, offset, length) -> ArrayBuffer
// md5, sha1, sha224, sha256, sha384, sha512; other names throw "Digest method not supported".
void mvmz_hash_install(mjs_ctx *ctx, mjs_val host);
