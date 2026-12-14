// String-array resolver for obfuscator.io-protected scripts. See strres.h for the rules.
//
// The pattern (obfuscator.io "string array" with rotation, as emitted in compact form):
//   function ARR(){const _0xa=['...',...];ARR=function(){return _0xa;};return ARR();}
//   function DEC(_0xb,_0xc){const _0xd=ARR();return DEC=function(_0xe,_0xf){...},DEC(_0xb,_0xc);}
//   (function(_0xg,_0xh){... rotate the array until a checksum matches ...}(ARR,0x12345));
// and everywhere else `ALIAS(0x1f2)`, where ALIAS is DEC or a local copy of it (`const _0xi=DEC`).
//
// Only those three definitions are evaluated, in a separate QuickJS runtime with a memory limit
// and a time limit; the game's own code never runs there. Every `ALIAS(0xNNN)` call outside the
// rotation loop becomes the string literal it returns (JSON.stringify, so the literal is exact).
// The rotation loop and the decoder stay in place: anything not resolved still works. Only code is
// read (not strings, template text, comments or regular expressions), and every use of an alias's
// name must be a definition, a copy or a call, else the original runs (no scopes are tracked).
// Strict: exactly one decoder and one array function, the rotation call found where expected,
// every decode a string, and the result must compile; otherwise NULL (run the original).
#define _GNU_SOURCE   // memmem
#include "strres.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host/clock.h"
#include "quickjs.h"

#define MAX_ALIASES 8192
#define ALIAS_SLOTS 16384
#define TIME_LIMIT_MS 3000.0
#define MEM_LIMIT (64u << 20)
#define MAX_LITERAL (64u << 10)        // one decoded string (property names are short)
#define MAX_GROWTH (4u << 20)          // the result: at most twice the script plus this

static int is_ident(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '$';
}

static int is_hex(char c)
{
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
}

// an obfuscator name "_0x" + hex digits at s[i] (not inside a longer identifier): its length, or 0
static size_t obf_name(const char *s, size_t len, size_t i)
{
    if (i + 3 >= len || s[i] != '_' || s[i + 1] != '0' || s[i + 2] != 'x')
        return 0;
    if (i > 0 && is_ident(s[i - 1]))
        return 0;
    size_t j = i + 3;
    while (j < len && is_hex(s[j]))
        j++;
    if (j == i + 3 || (j < len && is_ident(s[j])) || j - i > 20)
        return 0;
    return j - i;
}

static int starts(const char *s, size_t len, size_t i, const char *lit)
{
    size_t n = strlen(lit);
    return i + n <= len && !memcmp(s + i, lit, n);
}

// s[open] == '{' -> index of the matching '}' (string literals skipped), or (size_t)-1
static size_t match_brace(const char *s, size_t len, size_t open)
{
    int depth = 0;
    char q = 0;
    for (size_t i = open; i < len; i++) {
        char c = s[i];
        if (q) {
            if (c == '\\')
                i++;
            else if (c == q)
                q = 0;
            continue;
        }
        if (c == '\'' || c == '"' || c == '`')
            q = c;
        else if (c == '{')
            depth++;
        else if (c == '}' && --depth == 0)
            return i;
    }
    return (size_t)-1;
}

// ------------------------------------------------------------------ what is code
static int is_space(char c)
{
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\v' || c == '\f';
}

static int is_end(char c)   // what may follow a name copied into an alias: `_0xb=_0xa,` `;` `)`
{
    return c == ',' || c == ';' || c == ')';
}

// keywords after which an expression starts (a `/` there begins a regular expression)
static int expr_keyword(const char *w, size_t n)
{
    static const char *const kw[] = {"return", "typeof", "instanceof", "in", "of", "new", "delete",
                                     "void", "throw", "case", "do", "else", "yield", "await"};
    for (size_t k = 0; k < sizeof kw / sizeof kw[0]; k++)
        if (strlen(kw[k]) == n && !memcmp(kw[k], w, n))
            return 1;
    return 0;
}

#define TPL_DEPTH 64

// code[i] = 1 where src[i] is code; 0 inside a string, a template's text, a comment or a regular
// expression literal. A `/` begins a regular expression after an operator (not ++ or --), an
// opening bracket, a separator or an expression keyword, else it divides: the usual rule, which
// minified code keeps to. -1 if the script does not read that way (a string, comment, regular
// expression or template that never ends): the original runs then.
static int mark_code(const char *s, size_t len, uint8_t *code)
{
    int tpl[TPL_DEPTH];   // for each open ${ }: braces open inside it
    int nt = 0;
    char prev = 0, prev2 = 0;   // the last two code characters that are not spaces
    size_t word_at = 0, word_n = 0;   // the name or keyword that ends at prev, if any
    size_t i = 0;
    while (i < len) {
        char c = s[i];
        if (is_space(c)) {
            code[i++] = 1;
            continue;
        }
        size_t j;
        if (c == '\'' || c == '"') {
            for (j = i + 1; j < len && s[j] != c; j++) {
                if (s[j] == '\\')
                    j++;
                else if (s[j] == '\n')
                    return -1;
            }
            if (j >= len)
                return -1;
            memset(code + i, 0, j + 1 - i);
            prev2 = prev, prev = c, word_n = 0;
            i = j + 1;
            continue;
        }
        if (c == '`' || (c == '}' && nt && tpl[nt - 1] == 0)) {
            // a template's text: from its backquote, or from the end of a ${ }, to the next ${ or
            // the closing backquote
            if (c == '}')
                nt--;
            for (j = i + 1;; j++) {
                if (j >= len)
                    return -1;
                if (s[j] == '\\')
                    j++;
                else if (s[j] == '`' || (s[j] == '$' && j + 1 < len && s[j + 1] == '{'))
                    break;
            }
            if (s[j] == '`') {
                memset(code + i, 0, j + 1 - i);
                prev2 = prev, prev = '`', word_n = 0;
                i = j + 1;
                continue;
            }
            if (nt == TPL_DEPTH)
                return -1;
            memset(code + i, 0, j + 2 - i);
            tpl[nt++] = 0;
            prev2 = prev, prev = '{', word_n = 0;
            i = j + 2;
            continue;
        }
        if (c == '/' && i + 1 < len && s[i + 1] == '/') {
            for (j = i; j < len && s[j] != '\n'; j++)
                code[j] = 0;
            i = j;
            continue;
        }
        if (c == '/' && i + 1 < len && s[i + 1] == '*') {
            const char *e = memmem(s + i + 2, len - i - 2, "*/", 2);
            if (!e)
                return -1;
            j = (size_t)(e - s) + 2;
            memset(code + i, 0, j - i);
            i = j;
            continue;
        }
        if (c == '/') {
            int incdec = (prev == '+' || prev == '-') && prev2 == prev;
            int regex = word_n ? expr_keyword(s + word_at, word_n) : !incdec && (!prev || strchr("(,=:[!&|?{};+-*%<>~^", prev));
            if (regex) {
                int cls = 0;
                for (j = i + 1;; j++) {
                    if (j >= len || s[j] == '\n')
                        return -1;
                    if (s[j] == '\\')
                        j++;
                    else if (s[j] == '[')
                        cls = 1;
                    else if (s[j] == ']')
                        cls = 0;
                    else if (s[j] == '/' && !cls)
                        break;
                }
                memset(code + i, 0, j + 1 - i);
                prev2 = prev, prev = ')', word_n = 0;   // an operand: a `/` after it divides
                i = j + 1;
                continue;
            }
        }
        if (is_ident(c)) {
            for (j = i; j < len && is_ident(s[j]); j++)
                code[j] = 1;
            word_at = i, word_n = j - i;
            prev2 = prev, prev = s[j - 1];
            i = j;
            continue;
        }
        if (nt && c == '{')
            tpl[nt - 1]++;
        else if (nt && c == '}')
            tpl[nt - 1]--;
        code[i++] = 1;
        prev2 = prev, prev = c, word_n = 0;
    }
    return nt ? -1 : 0;
}

// ------------------------------------------------------------------ name set
typedef struct {
    char name[24];
} Slot;

static uint32_t hash_name(const char *s, size_t n)
{
    uint32_t h = 2166136261u;
    for (size_t i = 0; i < n; i++)
        h = (h ^ (uint8_t)s[i]) * 16777619u;
    return h;
}

// 1 if present (or inserted when add), 0 if absent, -1 if the table is full
static int set_has(Slot *t, int *count, const char *s, size_t n, int add)
{
    uint32_t h = hash_name(s, n);
    for (uint32_t k = 0; k < ALIAS_SLOTS; k++) {
        Slot *e = &t[(h + k) & (ALIAS_SLOTS - 1)];
        if (!e->name[0]) {
            if (!add)
                return 0;
            if (*count >= MAX_ALIASES)
                return -1;
            memcpy(e->name, s, n);
            e->name[n] = 0;
            (*count)++;
            return 1;
        }
        if (strlen(e->name) == n && !memcmp(e->name, s, n))
            return 1;
    }
    return -1;
}

// ------------------------------------------------------------------ sandbox
static double g_deadline;

#ifdef MVMZ_QJS_BELLARD
static int sandbox_interrupt(JSRuntime *rt, void *opaque)
#else
static int sandbox_interrupt(JSContext *rt, void *opaque)
#endif
{
    (void)rt;
    (void)opaque;
    return mvmz_mono_ms() > g_deadline;
}

#define LIT_TAB 65536   // decoded literals by call number (obfuscator.io numbers stay small)

static int fail(MvmzStrresInfo *info, const char *why)
{
    snprintf(info->why, sizeof info->why, "%s", why);
    return 0;
}

char *mvmz_strres_resolve(const char *src, size_t len, size_t *out_len, MvmzStrresInfo *info)
{
    memset(info, 0, sizeof *info);
    double t0 = mvmz_mono_ms();

    // 1. the decoder: function DEC(_0x..,_0x..){<const|var|let> _0x..=ARR();return DEC=function(
    size_t dec_at = 0, dec_n = 0, arr_n = 0;
    const char *arr = NULL;
    int ndec = 0;
    for (const char *p = src; (p = memmem(p, len - (size_t)(p - src), "function _0x", 12)); p += 12) {
        size_t i = (size_t)(p - src) + 9, n = obf_name(src, len, i);
        if (!n)
            continue;
        size_t j = i + n, a, b;
        if (!starts(src, len, j, "(") || !(a = obf_name(src, len, j + 1)) || !starts(src, len, j + 1 + a, ",") ||
            !(b = obf_name(src, len, j + 2 + a)) || !starts(src, len, j + 2 + a + b, "){"))
            continue;
        j += 4 + a + b;
        if (starts(src, len, j, "const "))
            j += 6;
        else if (starts(src, len, j, "var ") || starts(src, len, j, "let "))
            j += 4;
        else
            continue;
        size_t c = obf_name(src, len, j);
        if (!c || !starts(src, len, j + c, "="))
            continue;
        j += c + 1;
        size_t r = obf_name(src, len, j);
        if (!r || !starts(src, len, j + r, "();return "))
            continue;
        size_t k = j + r + 10;
        if (!starts(src, len, k, "") || k + n + 10 > len || memcmp(src + k, src + i, n) || !starts(src, len, k + n, "=function("))
            continue;
        ndec++;
        dec_at = (size_t)(p - src);
        dec_n = n;
        arr = src + j;
        arr_n = r;
    }
    if (ndec == 0)
        return NULL;   // not obfuscated this way: nothing to say
    info->found = 1;
    if (ndec > 1)
        return fail(info, "more than one decoder"), NULL;
    const char *dec = src + dec_at + 9;
    snprintf(info->decoder, sizeof info->decoder, "%.*s", (int)dec_n, dec);

    // 2. the definitions: function ARR(){...} (exactly one) and the decoder's body
    char key[64];
    snprintf(key, sizeof key, "function %.*s(){", (int)arr_n, arr);
    const char *ad = memmem(src, len, key, strlen(key));
    if (!ad || memmem(ad + 1, len - (size_t)(ad + 1 - src), key, strlen(key)))
        return fail(info, "string array function not found exactly once"), NULL;
    size_t arr_start = (size_t)(ad - src), arr_end = match_brace(src, len, arr_start + strlen(key) - 1);
    size_t dec_end = match_brace(src, len, (size_t)((const char *)memchr(src + dec_at, '{', len - dec_at) - src));
    if (arr_end == (size_t)-1 || dec_end == (size_t)-1)
        return fail(info, "unbalanced definitions"), NULL;

    // 3. the rotation: (function(_0x..,_0x..){...}(ARR,0x...));
    snprintf(key, sizeof key, "}(%.*s,0x", (int)arr_n, arr);
    const char *rk = memmem(src, len, key, strlen(key));
    if (!rk || memmem(rk + 1, len - (size_t)(rk + 1 - src), key, strlen(key)))
        return fail(info, "rotation call not found exactly once"), NULL;
    size_t rot_start = (size_t)-1;
    for (size_t i = (size_t)(rk - src); i-- > 0;)
        if (starts(src, len, i, "(function(")) {
            rot_start = i;
            break;
        }
    if (rot_start == (size_t)-1)
        return fail(info, "rotation function not found"), NULL;
    const char *rob = memchr(src + rot_start, '{', len - rot_start);
    if (!rob || match_brace(src, len, (size_t)(rob - src)) != (size_t)(rk - src))
        return fail(info, "rotation function does not end at its call"), NULL;
    size_t rot_end = (size_t)(rk - src) + strlen(key);
    while (rot_end < len && is_hex(src[rot_end]))
        rot_end++;
    if (!starts(src, len, rot_end, "));"))
        return fail(info, "rotation call has an unexpected form"), NULL;
    rot_end += 3;

    // 4. evaluate the three definitions in a sandbox
    JSRuntime *rt = JS_NewRuntime();
    if (!rt)
        return fail(info, "no sandbox runtime"), NULL;
    JS_SetMemoryLimit(rt, MEM_LIMIT);
    g_deadline = mvmz_mono_ms() + TIME_LIMIT_MS;
    JS_SetInterruptHandler(rt, sandbox_interrupt, NULL);
    JSContext *ctx = JS_NewContext(rt);
    char *out = NULL;
    char **lits = calloc(LIT_TAB, sizeof(char *));
    Slot *aliases = calloc(ALIAS_SLOTS, sizeof(Slot));
    uint8_t *code_at = malloc(len ? len : 1);
    int nalias = 0;
    if (!ctx || !aliases || !lits || !code_at) {
        fail(info, "out of memory");
        goto done;
    }
    // only code is read for aliases and calls: never a string's or a comment's text
    if (mark_code(src, len, code_at) != 0) {
        fail(info, "a string, comment or template that does not end");
        goto done;
    }
    {
        size_t al = arr_end + 1 - arr_start, dl = dec_end + 1 - dec_at, rl = rot_end - rot_start;
        char tail[160];
        snprintf(tail, sizeof tail,
                 "\nglobalThis.__lit=function(n){var v=%.*s(n);if(typeof v!=='string')throw 0;return JSON.stringify(v);};",
                 (int)dec_n, dec);
        size_t tl = strlen(tail), cl = al + 1 + dl + 1 + rl + tl;
        char *code = malloc(cl + 1);
        if (!code) {
            fail(info, "out of memory");
            goto done;
        }
        size_t o = 0;
        memcpy(code + o, src + arr_start, al), o += al, code[o++] = '\n';
        memcpy(code + o, src + dec_at, dl), o += dl, code[o++] = '\n';
        memcpy(code + o, src + rot_start, rl), o += rl;
        memcpy(code + o, tail, tl), o += tl;
        code[o] = 0;
        JSValue v = JS_Eval(ctx, code, o, "<strres>", JS_EVAL_TYPE_GLOBAL);
        free(code);
        if (JS_IsException(v)) {
            JS_FreeValue(ctx, JS_GetException(ctx));
            fail(info, "the string array setup did not run");
            goto done;
        }
        JS_FreeValue(ctx, v);
    }

    // 5. aliases: DEC, then every _0x name assigned from an alias (`_0xa=DEC,` `_0xb=_0xa;` ...).
    // Each pass reads the whole script and may find only one more: the time limit holds here too.
    set_has(aliases, &nalias, dec, dec_n, 1);
    g_deadline = t0 + TIME_LIMIT_MS;
    for (int grew = 1; grew;) {
        grew = 0;
        if (mvmz_mono_ms() > g_deadline) {
            fail(info, "time limit while finding aliases");
            goto done;
        }
        for (size_t i = 0; i < len; i++) {
            size_t n = src[i] == '_' && code_at[i] ? obf_name(src, len, i) : 0;
            if (!n)
                continue;
            size_t e = i + n;
            if (i > 0 && src[i - 1] == '.') {
                i = e - 1;
                continue;
            }
            size_t m;
            if (e < len && src[e] == '=' && (m = obf_name(src, len, e + 1)) && e + 1 + m < len &&
                is_end(src[e + 1 + m]) && set_has(aliases, &nalias, src + e + 1, m, 0) == 1) {
                int r = set_has(aliases, &nalias, src + i, n, 0);
                if (r == 0) {
                    if (set_has(aliases, &nalias, src + i, n, 1) < 0) {
                        fail(info, "too many aliases");
                        goto done;
                    }
                    grew = 1;
                }
            }
            i = e - 1;
        }
    }
    info->aliases = nalias;

    // 5b. every other use of an alias's name is one of those: its definition, the copy in another's,
    // or a call. Anything else (a parameter, another value assigned, a declaration of its own) is a
    // variable of that name that may not be the decoder there (names are not scoped here): the
    // original runs.
#define IN_DEFS(i) (((i) >= rot_start && (i) < rot_end) || ((i) >= dec_at && (i) <= dec_end) || ((i) >= arr_start && (i) <= arr_end))
    for (size_t i = 0; i < len; i++) {
        size_t n = src[i] == '_' && code_at[i] ? obf_name(src, len, i) : 0;
        if (!n)
            continue;
        size_t e = i + n, m;
        if ((i > 0 && src[i - 1] == '.') || IN_DEFS(i) || set_has(aliases, &nalias, src + i, n, 0) != 1) {
            i = e - 1;
            continue;
        }
        int call = e < len && src[e] == '(';
        int def = e + 1 < len && src[e] == '=' && (m = obf_name(src, len, e + 1)) && e + 1 + m < len &&
                  is_end(src[e + 1 + m]) && set_has(aliases, &nalias, src + e + 1, m, 0) == 1;
        int copy = i >= 2 && src[i - 1] == '=' && is_ident(src[i - 2]) && e < len && is_end(src[e]);
        if (!call && !def && !copy) {
            snprintf(info->why, sizeof info->why, "%.*s is also used otherwise (it may not be the decoder there)", (int)n,
                     src + i);
            goto done;
        }
        i = e - 1;
    }

    // 6. rewrite: ALIAS(0xNNN) -> literal, outside the rotation loop and the definitions
    {
        size_t cap = len + len / 4 + 1024, o = 0, limit = 2 * len + MAX_GROWTH;
        out = malloc(cap);
        JSValue global = JS_GetGlobalObject(ctx);
        JSValue litfn = JS_GetPropertyStr(ctx, global, "__lit");
        JS_FreeValue(ctx, global);
        size_t copied = 0;
        int ok = out != NULL;
        for (size_t i = 0; ok && i < len; i++) {
            size_t n = src[i] == '_' && code_at[i] ? obf_name(src, len, i) : 0;
            if (!n)
                continue;
            if ((info->resolved & 1023) == 1023 && mvmz_mono_ms() > g_deadline) {
                fail(info, "time limit while resolving");
                ok = 0;
                break;
            }
            size_t e = i + n;
            if (IN_DEFS(i) || (i > 0 && src[i - 1] == '.') || !starts(src, len, e, "(0x") || set_has(aliases, &nalias, src + i, n, 0) != 1) {
                i = e - 1;
                continue;
            }
            size_t h = e + 3;
            uint32_t num = 0;
            while (h < len && is_hex(src[h]) && h - e < 12)
                num = num * 16 + (uint32_t)(src[h] <= '9' ? src[h] - '0' : src[h] - 'a' + 10), h++;
            if (h == e + 3 || !starts(src, len, h, ")")) {
                i = e - 1;
                continue;
            }
            if (num >= LIT_TAB) {
                snprintf(info->why, sizeof info->why, "call number 0x%x out of range", num);
                ok = 0;
                break;
            }
            const char *lit = lits[num];
            if (!lit) {
                JSValue arg = JS_NewInt64(ctx, num), r = JS_Call(ctx, litfn, JS_UNDEFINED, 1, &arg);
                size_t sl = 0;
                const char *s = JS_IsException(r) ? NULL : JS_ToCStringLen(ctx, &sl, r);
                JS_FreeValue(ctx, r);
                if (!s) {
                    JS_FreeValue(ctx, JS_GetException(ctx));
                    snprintf(info->why, sizeof info->why, "decode of 0x%x failed", num);
                    ok = 0;
                    break;
                }
                if (sl > MAX_LITERAL) {
                    JS_FreeCString(ctx, s);
                    snprintf(info->why, sizeof info->why, "decode of 0x%x too long (%zu bytes)", num, sl);
                    ok = 0;
                    break;
                }
                lit = lits[num] = strdup(s);
                JS_FreeCString(ctx, s);
                if (!lit) {
                    ok = 0;
                    fail(info, "out of memory");
                    break;
                }
            }
            size_t ll = strlen(lit), need = o + (i - copied) + ll + (len - h) + 1;
            if (need > limit) {
                ok = 0;
                fail(info, "the resolved script would be too large");
                break;
            }
            if (need > cap) {
                cap = need + len / 4;
                char *nb = realloc(out, cap);
                if (!nb) {
                    ok = 0;
                    fail(info, "out of memory");
                    break;
                }
                out = nb;
            }
            memcpy(out + o, src + copied, i - copied), o += i - copied;
            memcpy(out + o, lit, ll), o += ll;
            copied = h + 1;
            info->resolved++;
            i = h;
        }
        JS_FreeValue(ctx, litfn);
        if (!ok) {
            info->resolved = 0;
            free(out);
            out = NULL;
            goto done;
        }
        if (o + (len - copied) + 1 > cap) {
            char *nb = realloc(out, o + (len - copied) + 1);
            if (!nb) {
                free(out);
                out = NULL;
                fail(info, "out of memory");
                goto done;
            }
            out = nb;
        }
        memcpy(out + o, src + copied, len - copied), o += len - copied;
        out[o] = 0;
        *out_len = o;
    }

    // 7. the result must compile
    {
        g_deadline = mvmz_mono_ms() + TIME_LIMIT_MS;
        JSValue f = JS_Eval(ctx, out, *out_len, "<strres-check>", JS_EVAL_TYPE_GLOBAL | JS_EVAL_FLAG_COMPILE_ONLY);
        if (JS_IsException(f)) {
            JS_FreeValue(ctx, JS_GetException(ctx));
            free(out);
            out = NULL;
            info->resolved = 0;
            fail(info, "the resolved script does not compile");
        }
        JS_FreeValue(ctx, f);
    }

done:
    if (lits)
        for (size_t k = 0; k < LIT_TAB; k++)
            free(lits[k]);
    free(lits);
    free(aliases);
    free(code_at);
    if (ctx)
        JS_FreeContext(ctx);
    JS_FreeRuntime(rt);
    if (!out)
        info->resolved = 0;
    info->ms = mvmz_mono_ms() - t0;
    return out;
}
