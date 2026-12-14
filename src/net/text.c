#include "net/text.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// (buffer, offset, length) -> bytes, checked against the buffer's size
static const uint8_t *bytes_arg(mjs_ctx *ctx, int argc, mjs_val *argv, size_t *len)
{
    // the numbers first: converting them may run game code that frees the buffer
    double off = 0, n = -1;
    if (argc > 1)
        mjs_to_float64(ctx, &off, argv[1]);
    if (argc > 2)
        mjs_to_float64(ctx, &n, argv[2]);
    size_t size;
    uint8_t *buf = argc > 0 ? mjs_get_array_buffer(ctx, &size, argv[0]) : NULL;
    if (!buf)
        return NULL;
    if (argc <= 2)
        n = (double)size;
    if (!(off >= 0) || off > (double)size)
        off = (double)size;
    if (!(n >= 0) || off + n > (double)size)
        n = (double)size - off;
    *len = (size_t)n;
    return buf + (size_t)off;
}

MJS_FN(t_utf8_decode)
{
    size_t len = 0;
    const uint8_t *p = bytes_arg(ctx, argc, argv, &len);
    if (!p)
        return mjs_throw_type_error(ctx, "utf8Decode: not an ArrayBuffer");
    int keep_bom = argc > 3 && mjs_to_bool(ctx, argv[3]);
    if (!keep_bom && len >= 3 && p[0] == 0xef && p[1] == 0xbb && p[2] == 0xbf) {
        p += 3;
        len -= 3;
    }
    return mjs_new_string_len(ctx, (const char *)p, len);
}

MJS_FN(t_utf16le_decode)
{
    size_t len = 0;
    const uint8_t *p = bytes_arg(ctx, argc, argv, &len);
    if (!p)
        return mjs_throw_type_error(ctx, "utf16leDecode: not an ArrayBuffer");
    int keep_bom = argc > 3 && mjs_to_bool(ctx, argv[3]);
    if (!keep_bom && len >= 2 && p[0] == 0xff && p[1] == 0xfe) {
        p += 2;
        len -= 2;
    }
    // to UTF-8 (lone surrogates become U+FFFD), then one JS string
    size_t n = len / 2;
    char *out = malloc(n * 3 + 4);
    if (!out)
        return mjs_throw_out_of_memory(ctx);
    size_t o = 0;
    for (size_t i = 0; i < n; i++) {
        uint32_t c = p[2 * i] | (uint32_t)p[2 * i + 1] << 8;
        if (c >= 0xd800 && c < 0xdc00 && i + 1 < n) {
            uint32_t d = p[2 * i + 2] | (uint32_t)p[2 * i + 3] << 8;
            if (d >= 0xdc00 && d < 0xe000) {
                c = 0x10000 + ((c - 0xd800) << 10) + (d - 0xdc00);
                i++;
            } else {
                c = 0xfffd;
            }
        } else if (c >= 0xd800 && c < 0xe000) {
            c = 0xfffd;
        }
        if (c < 0x80) {
            out[o++] = (char)c;
        } else if (c < 0x800) {
            out[o++] = (char)(0xc0 | c >> 6);
            out[o++] = (char)(0x80 | (c & 63));
        } else if (c < 0x10000) {
            out[o++] = (char)(0xe0 | c >> 12);
            out[o++] = (char)(0x80 | (c >> 6 & 63));
            out[o++] = (char)(0x80 | (c & 63));
        } else {
            out[o++] = (char)(0xf0 | c >> 18);
            out[o++] = (char)(0x80 | (c >> 12 & 63));
            out[o++] = (char)(0x80 | (c >> 6 & 63));
            out[o++] = (char)(0x80 | (c & 63));
        }
    }
    mjs_val s = mjs_new_string_len(ctx, out, o);
    free(out);
    return s;
}

MJS_FN(t_utf8_encode)
{
    size_t len;
    const char *s = mjs_to_cstring_len(ctx, &len, argc ? argv[0] : MJS_UNDEFINED);
    if (!s)
        return MJS_EXCEPTION;
    mjs_val ab = mjs_new_array_buffer_copy(ctx, (const uint8_t *)s, len);
    mjs_free_cstring(ctx, s);
    return ab;
}

void mvmz_text_install(mjs_ctx *ctx, mjs_val host)
{
    mjs_set_property_str(ctx, host, "utf8Decode", mjs_new_function(ctx, t_utf8_decode, "utf8Decode", 4));
    mjs_set_property_str(ctx, host, "utf16leDecode", mjs_new_function(ctx, t_utf16le_decode, "utf16leDecode", 4));
    mjs_set_property_str(ctx, host, "utf8Encode", mjs_new_function(ctx, t_utf8_encode, "utf8Encode", 1));
}
