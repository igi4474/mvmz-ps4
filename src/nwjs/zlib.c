#include "nwjs/zlib.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// from stb_image / stb_image_write (implemented in src/media/stb_impl.c)
char *stbi_zlib_decode_malloc_guesssize_headerflag(const char *buffer, int len, int initial_size, int *outlen,
                                                   int parse_header);
const char *stbi_failure_reason(void);
unsigned char *stbi_zlib_compress(unsigned char *data, int data_len, int *out_len, int quality);

enum { FMT_ZLIB, FMT_RAW, FMT_GZIP, FMT_AUTO };

static mjs_val throw_z(mjs_ctx *ctx, const char *code, int errnum, const char *msg)
{
    mjs_val err = mjs_new_error(ctx);
    mjs_set_property_str(ctx, err, "message", mjs_new_string(ctx, msg));
    mjs_set_property_str(ctx, err, "code", mjs_new_string(ctx, code));
    mjs_set_property_str(ctx, err, "errno", mjs_new_int32(ctx, errnum));
    return mjs_throw(ctx, err);
}

// argv[0..2] = ArrayBuffer, offset, length -> pointer and length, or NULL with an exception set.
// The numbers first: converting them may run game code that frees the buffer.
static const uint8_t *bytes_arg(mjs_ctx *ctx, mjs_val *argv, size_t *len)
{
    int64_t off, n;
    if (mjs_to_int64(ctx, &off, argv[1]) || mjs_to_int64(ctx, &n, argv[2]))
        return NULL;
    size_t size;
    uint8_t *p = mjs_get_array_buffer(ctx, &size, argv[0]);
    if (!p)
        return NULL;
    if (off < 0 || n < 0 || (uint64_t)off > size || (uint64_t)n > size - (uint64_t)off || n > 0x7fffffff) {
        mjs_throw_range_error(ctx, "zlib: byte range out of bounds");
        return NULL;
    }
    *len = (size_t)n;
    return p + off;
}

// takes ownership of p (malloc'd)
static mjs_val new_ab(mjs_ctx *ctx, uint8_t *p, size_t n)
{
    if (n == 0) {
        free(p);
        return mjs_new_array_buffer_copy(ctx, NULL, 0);
    }
    return mjs_new_array_buffer_malloced(ctx, p, n);
}

static uint32_t crc32_update(uint32_t crc, const uint8_t *p, size_t n)
{
    static uint32_t table[256];
    if (!table[1])
        for (uint32_t i = 0; i < 256; i++) {
            uint32_t c = i;
            for (int k = 0; k < 8; k++)
                c = c & 1 ? 0xedb88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
    crc = ~crc;
    while (n--)
        crc = table[(crc ^ *p++) & 255] ^ (crc >> 8);
    return ~crc;
}

// length of the gzip member header at p, or 0 if it is not one
static size_t gzip_header_len(const uint8_t *p, size_t n)
{
    if (n < 10 || p[0] != 0x1f || p[1] != 0x8b || p[2] != 8)
        return 0;
    int flags = p[3];
    size_t i = 10;
    if (flags & 4) {  // FEXTRA
        if (i + 2 > n)
            return 0;
        i += 2 + (p[i] | p[i + 1] << 8);
    }
    if (flags & 8) {  // FNAME
        while (i < n && p[i])
            i++;
        i++;
    }
    if (flags & 16) {  // FCOMMENT
        while (i < n && p[i])
            i++;
        i++;
    }
    if (flags & 2)  // FHCRC
        i += 2;
    return i <= n ? i : 0;
}

MJS_FN(z_inflate)
{
    size_t n;
    const uint8_t *p = bytes_arg(ctx, argv, &n);
    if (!p)
        return MJS_EXCEPTION;
    int fmt;
    if (mjs_to_int32(ctx, &fmt, argv[3]))
        return MJS_EXCEPTION;
    if (fmt == FMT_AUTO)
        fmt = n >= 2 && p[0] == 0x1f && p[1] == 0x8b ? FMT_GZIP : FMT_ZLIB;
    int header = 0;
    if (fmt == FMT_GZIP) {
        size_t h = gzip_header_len(p, n);
        if (!h)
            return throw_z(ctx, n < 10 ? "Z_BUF_ERROR" : "Z_DATA_ERROR", n < 10 ? -5 : -3,
                           n < 10 ? "unexpected end of file" : "incorrect header check");
        p += h;
        n -= h;
    } else if (fmt == FMT_ZLIB) {
        if (n < 2)
            return throw_z(ctx, "Z_BUF_ERROR", -5, "unexpected end of file");
        if ((p[0] & 15) != 8 || ((p[0] << 8) | p[1]) % 31)
            return throw_z(ctx, "Z_DATA_ERROR", -3, "incorrect header check");
        header = 1;
    }
    int out_len = 0;
    char *out = stbi_zlib_decode_malloc_guesssize_headerflag((const char *)p, (int)n, n < 4096 ? 16384 : (int)n * 4,
                                                             &out_len, header);
    if (!out) {
        const char *why = stbi_failure_reason();
        if (why && (strstr(why, "unexpected end") || strstr(why, "outofdata")))
            return throw_z(ctx, "Z_BUF_ERROR", -5, "unexpected end of file");
        char msg[128];
        snprintf(msg, sizeof msg, "invalid compressed data (%s)", why ? why : "?");
        return throw_z(ctx, "Z_DATA_ERROR", -3, msg);
    }
    return new_ab(ctx, (uint8_t *)out, (size_t)out_len);
}

MJS_FN(z_deflate)
{
    size_t n;
    const uint8_t *p = bytes_arg(ctx, argv, &n);
    if (!p)
        return MJS_EXCEPTION;
    int fmt, level;
    if (mjs_to_int32(ctx, &fmt, argv[3]) || mjs_to_int32(ctx, &level, argv[4]))
        return MJS_EXCEPTION;
    // stb's "quality" is its hash-chain length; at least 5. Node level 1..9 (-1 = 6).
    int quality = level < 0 ? 8 : level < 5 ? 5 : level + 2;
    int zlen = 0;
    uint8_t *z;
    if (n == 0) {
        // stb writes no block for empty input (not a valid stream): Node's empty stream is one
        // empty fixed-code block, 03 00, after the header and before adler32 = 1
        static const uint8_t empty_zlib[8] = {0x78, 0x9c, 0x03, 0x00, 0x00, 0x00, 0x00, 0x01};
        z = malloc(sizeof empty_zlib);
        if (z)
            memcpy(z, empty_zlib, sizeof empty_zlib);
        zlen = sizeof empty_zlib;
    } else
        z = stbi_zlib_compress((uint8_t *)p, (int)n, &zlen, quality);
    if (!z || zlen < 6) {
        free(z);
        return mjs_throw_out_of_memory(ctx);
    }
    if (fmt == FMT_ZLIB)
        return new_ab(ctx, z, (size_t)zlen);
    // raw: drop the 2-byte header and the adler32 trailer; gzip: wrap the raw stream
    size_t raw = (size_t)zlen - 6;
    size_t total = fmt == FMT_GZIP ? raw + 18 : raw;
    uint8_t *out = malloc(total ? total : 1);
    if (!out) {
        free(z);
        return mjs_throw_out_of_memory(ctx);
    }
    uint8_t *w = out;
    if (fmt == FMT_GZIP) {
        static const uint8_t hdr[10] = {0x1f, 0x8b, 8, 0, 0, 0, 0, 0, 0, 3};  // OS: unix, as Node
        memcpy(w, hdr, 10);
        w += 10;
    }
    memcpy(w, z + 2, raw);
    w += raw;
    free(z);
    if (fmt == FMT_GZIP) {
        uint32_t crc = crc32_update(0, p, n), size = (uint32_t)n;
        for (int i = 0; i < 4; i++)
            *w++ = (uint8_t)(crc >> (8 * i));
        for (int i = 0; i < 4; i++)
            *w++ = (uint8_t)(size >> (8 * i));
    }
    return new_ab(ctx, out, total);
}

MJS_FN(z_crc32)
{
    size_t n;
    const uint8_t *p = bytes_arg(ctx, argv, &n);
    if (!p)
        return MJS_EXCEPTION;
    int32_t crc = 0;
    if (argc > 3 && mjs_to_int32(ctx, &crc, argv[3]))   // ToUint32: the same bits
        return MJS_EXCEPTION;
    return mjs_new_uint32(ctx, crc32_update((uint32_t)crc, p, n));
}

void mvmz_zlib_install(mjs_ctx *ctx, mjs_val host)
{
    mjs_set_property_str(ctx, host, "zlibInflate", mjs_new_function(ctx, z_inflate, "zlibInflate", 4));
    mjs_set_property_str(ctx, host, "zlibDeflate", mjs_new_function(ctx, z_deflate, "zlibDeflate", 5));
    mjs_set_property_str(ctx, host, "zlibCrc32", mjs_new_function(ctx, z_crc32, "zlibCrc32", 4));
}
