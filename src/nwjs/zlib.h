#pragma once
#include "js/mvmz_js.h"
#ifdef MVMZ_JS_JSC   // the JSC copy links next to the QuickJS one (JSC trial)
#define mvmz_zlib_install mvmz_jsc_zlib_install
#endif

// Native side of the NW.js `zlib` module (the JS module is in src/nwjs/nwjs.js), on the zlib
// coder stb_image and stb_image_write already carry, so no extra library.
//   zlibInflate(ArrayBuffer, offset, length, format) -> ArrayBuffer
//   zlibDeflate(ArrayBuffer, offset, length, format, level) -> ArrayBuffer
//   zlibCrc32(ArrayBuffer, offset, length, crc) -> number
// format: 0 zlib, 1 raw deflate, 2 gzip, 3 zlib or gzip by the header (inflate only).
// Failures throw Node-style errors (code Z_DATA_ERROR / Z_BUF_ERROR, errno -3 / -5).
// Checksums in the input (adler32, gzip crc) are not verified.
// stb's encoder uses fixed Huffman codes only: valid streams that any inflater reads, but on
// data with few repeats about twice the size zlib makes (repeats compress well). A full deflater
// (miniz) is the upgrade if a game's saves get too big.
void mvmz_zlib_install(mjs_ctx *ctx, mjs_val host);
