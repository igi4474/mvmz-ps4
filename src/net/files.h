#pragma once
#include <stddef.h>

// The game's file layer. Games ship from Windows, where file names are case-insensitive, and mix
// cases (measured: a plugin loads `Fonts/...` from a `fonts/` folder), so every lookup falls back
// to a case-insensitive match, one path component at a time, with a per-folder listing cache.
//
// Paths are confined to a set of roots: the game folder and, for NW.js saves, any extra root
// added with mvmz_files_add_root (the save folder lives inside the game folder in MV/MZ, so
// normally there is just one). A path that leaves every root (via `..` or an absolute path
// elsewhere) is refused, and so is any path through a symbolic link below a root (games ship none;
// a link could point anywhere). A root's own name may not hold a backslash.

// Sets the game folder (the folder holding index.html). Clears the cache.
int mvmz_files_init(const char *game_root);
const char *mvmz_files_root(void);
// An extra folder JS may read and write (absolute, no trailing '/'). Returns 0 or -1 (too many).
int mvmz_files_add_root(const char *abs_root);

// rel: '/'-separated path relative to the game folder (a URL path, already percent-decoded).
// Writes the real path to out. Returns 1 file, 2 folder, 0 missing or refused.
int mvmz_files_resolve(const char *rel, char *out, size_t outsz);

// abs: an absolute path (NW.js fs). Normalises it (`.`, `..`, `//`, backslashes) and checks that
// it lies inside a root. Returns 1 file, 2 folder, 0 missing (out still holds the normalised path,
// with existing components in their real case: fine for creating a file), -1 refused.
int mvmz_files_resolve_abs(const char *abs, char *out, size_t outsz);

// Forget cached listings (call after creating, renaming or deleting files). NULL = everything.
void mvmz_files_invalidate(const char *real_dir);
