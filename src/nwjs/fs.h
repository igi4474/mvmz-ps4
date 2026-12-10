#pragma once
#include "quickjs.h"

// Native side of the NW.js `fs` module (the JS module is src/nwjs/nwjs.js). Absolute paths only,
// confined to the game folder and the other roots of src/net/files.h; anything else fails with
// EACCES and is logged. Failures throw Node-style errors (message "ENOENT: ...", .code, .errno,
// .syscall, .path). Writes go to a temporary file that is renamed over the target, so a save
// is never half-written (and a hard-linked file is replaced, not changed in place).
//   fsStat(p) -> {kind: 1 file / 2 folder, size, mtimeMs}
//   fsRead(p, text) -> string | ArrayBuffer
//   fsWrite(p, string | ArrayBuffer, append)
//   fsMkdir(p, recursive)   fsReaddir(p) -> [names]   fsUnlink(p)   fsRmdir(p)
//   fsRename(from, to)      fsCopy(from, to)
void mvmz_fs_install(JSContext *ctx, JSValue host);
