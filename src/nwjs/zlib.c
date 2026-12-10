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

static JSValue throw_z(JSContext *ctx, const char *code, int errnum, const char *msg)
{
    JSValue err = JS_NewError(ctx);
    JS_SetPropertyStr(ctx, err, "message", JS_NewString(ctx, msg));
    JS_SetPropertyStr(ctx, err, "code", JS_NewString(ctx, code));
    JS_SetPropertyStr(ctx, err, "errno", JS_NewInt32(ctx, errnum));
    return JS_Throw(ctx, err);
}

// argv[0..2] = ArrayBuffer, offset, length -> pointer and length, or NULL with an exception set
static const uint8_t *bytes_arg(JSContext *ctx, JSValueConst *argv, size_t *len)
{
    size_t size;
    uint8_t *p = JS_GetArrayBuffer(ctx, &size, argv[0]);
    if (!p)
        return NULL;
    int64_t off, n;
    if (JS_ToInt64(ctx, &off, argv[1]) || JS_ToInt64(ctx, &n, argv[2]))
        return NULL;
    if (off < 0 || n < 0 || (uint64_t)(off + n) > size || n > 0x7fffffff) {
        JS_ThrowRangeError(ctx, "zlib: byte range out of bounds");
        return NULL;
    }
    *len = (size_t)n;
    return p + off;
}

// the project uses the quickjs-ng ArrayBuffer API on both engines (realloc function, size 0 frees)
static void *realloc_ab(JSRuntime *rt, void *opaque, void *ptr, size_t size)
{
    (void)rt;
    (void)opaque;
    if (!size) {
        free(ptr);
        return NULL;
    }
    return realloc(ptr, size);
}

// takes ownership of p (malloc'd)
static JSValue new_ab(JSContext *ctx, uint8_t *p, size_t n)
{
    if (n == 0) {
        free(p);
        return JS_NewArrayBufferCopy(ctx, NULL, 0);
    }
    return JS_NewArrayBuffer(ctx, p, n, 0, realloc_ab, NULL, 0);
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

static JSValue z_inflate(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    size_t n;
    const uint8_t *p = bytes_arg(ctx, argv, &n);
    if (!p)
        return JS_EXCEPTION;
    int fmt;
    if (JS_ToInt32(ctx, &fmt, argv[3]))
        return JS_EXCEPTION;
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

static JSValue z_deflate(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    size_t n;
    const uint8_t *p = bytes_arg(ctx, argv, &n);
    if (!p)
        return JS_EXCEPTION;
    int fmt, level;
    if (JS_ToInt32(ctx, &fmt, argv[3]) || JS_ToInt32(ctx, &level, argv[4]))
        return JS_EXCEPTION;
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
        return JS_ThrowOutOfMemory(ctx);
    }
    if (fmt == FMT_ZLIB)
        return new_ab(ctx, z, (size_t)zlen);
    // raw: drop the 2-byte header and the adler32 trailer; gzip: wrap the raw stream
    size_t raw = (size_t)zlen - 6;
    size_t total = fmt == FMT_GZIP ? raw + 18 : raw;
    uint8_t *out = malloc(total ? total : 1);
    if (!out) {
        free(z);
        return JS_ThrowOutOfMemory(ctx);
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

static JSValue z_crc32(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    size_t n;
    const uint8_t *p = bytes_arg(ctx, argv, &n);
    if (!p)
        return JS_EXCEPTION;
    uint32_t crc = 0;
    if (argc > 3 && JS_ToUint32(ctx, &crc, argv[3]))
        return JS_EXCEPTION;
    return JS_NewUint32(ctx, crc32_update(crc, p, n));
}

void mvmz_zlib_install(JSContext *ctx, JSValue host)
{
    JS_SetPropertyStr(ctx, host, "zlibInflate", JS_NewCFunction(ctx, z_inflate, "zlibInflate", 4));
    JS_SetPropertyStr(ctx, host, "zlibDeflate", JS_NewCFunction(ctx, z_deflate, "zlibDeflate", 5));
    JS_SetPropertyStr(ctx, host, "zlibCrc32", JS_NewCFunction(ctx, z_crc32, "zlibCrc32", 4));
}
