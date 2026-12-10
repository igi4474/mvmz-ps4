#pragma once
#include "quickjs.h"

// Native hashes for the NW.js `crypto` module (src/nwjs/nwjs.js):
//   hashDigest(name, ArrayBuffer, offset, length) -> ArrayBuffer
// md5, sha1, sha224, sha256, sha384, sha512; other names throw "Digest method not supported".
void mvmz_hash_install(JSContext *ctx, JSValue host);
