// Native LZString.compressToBase64 for MV games (lz-string 1.3.x, the version MV ships in
// js/libs/lz-string.js): MV compresses every save with it, on the game thread, and games that
// autosave on map transfers pay for it on each transfer (mv-coffin: ~40 ms of a 100 ms frame on
// the PC, several hundred ms on the PS4). Written from the library's algorithm; the output must be
// identical to the JS version (tests/js/lzstring.js compares them).
//
// lz-string 1.3.x: compress() is an LZW variant over UTF-16 code units that writes variable-width
// codes LSB-first into 16-bit characters (MSB-first within each); compressToBase64() encodes those
// characters as big-endian byte pairs in standard base64 with '=' padding.
//   lzCompressToBase64(string) -> string
#include "nwjs/lzstring.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint16_t *out;      // 16-bit output characters
    size_t n, cap;
    uint32_t val;       // bits of the character being filled
    int pos;            // bits in it so far - 1 (the JS "position")
    int oom;
} Bits;

static void put_char(Bits *b, uint16_t c)
{
    if (b->n == b->cap) {
        size_t cap = b->cap ? b->cap * 2 : 1024;
        uint16_t *p = realloc(b->out, cap * sizeof *p);
        if (!p) {
            b->oom = 1;
            return;
        }
        b->out = p;
        b->cap = cap;
    }
    b->out[b->n++] = c;
}

static void put_bit(Bits *b, unsigned bit)
{
    b->val = (b->val << 1) | (bit & 1);
    if (b->pos == 15) {
        b->pos = 0;
        put_char(b, (uint16_t)b->val);
        b->val = 0;
    } else
        b->pos++;
}

static void put_lsb(Bits *b, uint32_t value, int nbits)   // value, least significant bit first
{
    for (int i = 0; i < nbits; i++) {
        put_bit(b, value & 1);
        value >>= 1;
    }
}

// dictionary of the strings w+c as (code of w, unit c) -> code
typedef struct {
    uint64_t *keys;     // (w + 1) << 16 | c; 0 = empty
    uint32_t *vals;
    size_t mask;
} Dict;

static uint64_t mix(uint64_t k)
{
    k ^= k >> 33;
    k *= 0xff51afd7ed558ccdULL;
    k ^= k >> 33;
    return k;
}

static int dict_find(const Dict *d, uint64_t key, uint32_t *val)
{
    for (size_t i = mix(key) & d->mask;; i = (i + 1) & d->mask) {
        if (!d->keys[i])
            return 0;
        if (d->keys[i] == key) {
            *val = d->vals[i];
            return 1;
        }
    }
}

static void dict_put(Dict *d, uint64_t key, uint32_t val)
{
    size_t i = mix(key) & d->mask;
    while (d->keys[i])
        i = (i + 1) & d->mask;
    d->keys[i] = key;
    d->vals[i] = val;
}

typedef struct {
    int32_t *code;      // code of each single unit, -1 = not seen
    uint8_t *to_create; // single units whose code has not been written yet
    uint32_t enlarge_in, dict_size;
    int num_bits;
} State;

static void grow(State *s)
{
    if (--s->enlarge_in == 0) {
        s->enlarge_in = 1u << s->num_bits;
        s->num_bits++;
    }
}

// writes the code for w (a single unit when w_unit >= 0)
static void emit_w(State *s, Bits *b, uint32_t w_code, int w_unit)
{
    if (w_unit >= 0 && s->to_create[w_unit]) {
        if (w_unit < 256) {
            put_lsb(b, 0, s->num_bits);
            put_lsb(b, (uint32_t)w_unit, 8);
        } else {
            put_lsb(b, 1, s->num_bits);
            put_lsb(b, (uint32_t)w_unit, 16);
        }
        grow(s);
        s->to_create[w_unit] = 0;
    } else
        put_lsb(b, w_code, s->num_bits);
    grow(s);
}

// lz-string 1.3.x compress(): returns the 16-bit characters (caller frees) or NULL
static uint16_t *lz_compress(const uint16_t *in, size_t n, size_t *out_n)
{
    Bits b = {0};
    State s = {0};
    Dict d = {0};
    size_t slots = 64;
    while (slots < n * 2 + 64)
        slots <<= 1;
    d.mask = slots - 1;
    d.keys = calloc(slots, sizeof *d.keys);
    d.vals = malloc(slots * sizeof *d.vals);
    s.code = malloc(65536 * sizeof *s.code);
    s.to_create = calloc(65536, 1);
    if (!d.keys || !d.vals || !s.code || !s.to_create)
        goto fail;
    memset(s.code, 0xff, 65536 * sizeof *s.code);
    s.enlarge_in = 2;
    s.dict_size = 3;
    s.num_bits = 2;
    int64_t w = -1;      // code of w; -1: w is ""
    int w_unit = -1;     // w's unit when w is a single unit
    for (size_t i = 0; i < n; i++) {
        uint16_t c = in[i];
        if (s.code[c] < 0) {
            s.code[c] = (int32_t)s.dict_size++;
            s.to_create[c] = 1;
        }
        if (w < 0) {     // wc == c, in the dictionary
            w = s.code[c];
            w_unit = c;
            continue;
        }
        uint64_t key = (uint64_t)(w + 1) << 16 | c;
        uint32_t found;
        if (dict_find(&d, key, &found)) {
            w = found;
            w_unit = -1;
            continue;
        }
        emit_w(&s, &b, (uint32_t)w, w_unit);
        dict_put(&d, key, s.dict_size++);
        w = s.code[c];
        w_unit = c;
    }
    if (w >= 0)
        emit_w(&s, &b, (uint32_t)w, w_unit);
    put_lsb(&b, 2, s.num_bits);   // end of stream
    for (;;) {                    // flush the last character
        b.val <<= 1;
        if (b.pos == 15) {
            put_char(&b, (uint16_t)b.val);
            break;
        }
        b.pos++;
    }
    if (b.oom)
        goto fail;
    free(d.keys);
    free(d.vals);
    free(s.code);
    free(s.to_create);
    *out_n = b.n;
    return b.out ? b.out : malloc(1);
fail:
    free(b.out);
    free(d.keys);
    free(d.vals);
    free(s.code);
    free(s.to_create);
    return NULL;
}

// UTF-16 units from QuickJS's CESU-8 (surrogates are separate 3-byte sequences)
static uint16_t *to_units(const char *p, size_t len, size_t *n)
{
    uint16_t *u = malloc((len + 1) * sizeof *u);
    if (!u)
        return NULL;
    size_t k = 0;
    const unsigned char *s = (const unsigned char *)p, *e = s + len;
    while (s < e) {
        unsigned c = *s;
        if (c < 0x80) {
            u[k++] = (uint16_t)c;
            s++;
        } else if ((c & 0xe0) == 0xc0 && s + 1 < e) {
            u[k++] = (uint16_t)((c & 0x1f) << 6 | (s[1] & 0x3f));
            s += 2;
        } else if ((c & 0xf0) == 0xe0 && s + 2 < e) {
            u[k++] = (uint16_t)((c & 0x0f) << 12 | (s[1] & 0x3f) << 6 | (s[2] & 0x3f));
            s += 3;
        } else if ((c & 0xf8) == 0xf0 && s + 3 < e) {   // not expected with CESU-8; as a pair
            unsigned cp = (c & 0x07) << 18 | (s[1] & 0x3f) << 12 | (s[2] & 0x3f) << 6 | (s[3] & 0x3f);
            cp -= 0x10000;
            u[k++] = (uint16_t)(0xd800 | cp >> 10);
            u[k++] = (uint16_t)(0xdc00 | (cp & 0x3ff));
            s += 4;
        } else {
            u[k++] = 0xfffd;
            s++;
        }
    }
    *n = k;
    return u;
}

static JSValue lz_compress_b64(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    if (argc < 1 || JS_IsNull(argv[0]) || JS_IsUndefined(argv[0]))
        return JS_NewString(ctx, "");
    size_t len;
    const char *str = JS_ToCStringLen2(ctx, &len, argv[0], 1);
    if (!str)
        return JS_EXCEPTION;
    size_t n;
    uint16_t *units = to_units(str, len, &n);
    JS_FreeCString(ctx, str);
    if (!units)
        return JS_ThrowOutOfMemory(ctx);
    size_t m;
    uint16_t *cc = lz_compress(units, n, &m);
    free(units);
    if (!cc)
        return JS_ThrowOutOfMemory(ctx);
    // base64 of the characters as big-endian byte pairs, '=' padded
    static const char k[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    size_t nbytes = m * 2, olen = (nbytes + 2) / 3 * 4;
    char *o = malloc(olen + 1);
    if (!o) {
        free(cc);
        return JS_ThrowOutOfMemory(ctx);
    }
    size_t j = 0;
    for (size_t i = 0; i < nbytes; i += 3) {
        unsigned b0 = (cc[i / 2] >> ((i & 1) ? 0 : 8)) & 0xff;
        int have1 = i + 1 < nbytes, have2 = i + 2 < nbytes;
        unsigned b1 = have1 ? (cc[(i + 1) / 2] >> (((i + 1) & 1) ? 0 : 8)) & 0xff : 0;
        unsigned b2 = have2 ? (cc[(i + 2) / 2] >> (((i + 2) & 1) ? 0 : 8)) & 0xff : 0;
        o[j++] = k[b0 >> 2];
        o[j++] = k[(b0 & 3) << 4 | b1 >> 4];
        o[j++] = have1 ? k[(b1 & 15) << 2 | b2 >> 6] : '=';
        o[j++] = have2 ? k[b2 & 63] : '=';
    }
    free(cc);
    JSValue r = JS_NewStringLen(ctx, o, j);
    free(o);
    return r;
}

void mvmz_lzstring_install(JSContext *ctx, JSValue host)
{
    JS_SetPropertyStr(ctx, host, "lzCompressToBase64", JS_NewCFunction(ctx, lz_compress_b64, "lzCompressToBase64", 1));
}
