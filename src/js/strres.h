// String-array resolver for obfuscator.io-protected scripts (user decision 2026-12-10).
//
// Obfuscated plugins look up nearly every property name through a decoder function
// (`this[_0x45ca(0x1f2)]` instead of `this.name`): a call plus a computed-key lookup for each
// access, about half of a heavy plugin set's frame time on the PS4. This resolves those calls to
// the strings they return, in memory, when the script is loaded.
//
// Rules: generic for the obfuscator.io string-array pattern (not tied to one plugin vendor); the
// result is used only if everything checks out (the pattern matches exactly, every decode returns
// a string, the result compiles), otherwise the original source runs unchanged. The modified source
// lives in memory only: it is never written anywhere. Bounded: 3 s, a 64 MB sandbox, decoded
// strings up to 64 KB, a result up to twice the script plus 4 MB.
#pragma once
#include <stddef.h>

typedef struct {
    int found;              // 1 if the script has the pattern at all
    int resolved;           // calls replaced
    int aliases;            // names the decoder is reached through
    double ms;              // time taken
    char decoder[24];       // the decoder's name
    char why[160];          // why the original is used (found && !resolved)
} MvmzStrresInfo;

// Returns a malloc'd resolved source (length in *out_len), or NULL to run the original.
char *mvmz_strres_resolve(const char *src, size_t len, size_t *out_len, MvmzStrresInfo *info);
