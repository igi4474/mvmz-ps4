#!/usr/bin/env bash
# Fetches the C libraries the runtime compiles from source (both PC and PS4, cmake/deps.cmake) at
# pinned commits into $MVMZ_DEPS_SRC (default ~/ps4/src/mvmz-deps). Licences: THIRD_PARTY_NOTICES.md.
set -euo pipefail
SRC="${MVMZ_DEPS_SRC:-$HOME/ps4/src/mvmz-deps}"
mkdir -p "$SRC"
get() {  # name url tag commit
  if [ ! -d "$SRC/$1/.git" ]; then
    git -c advice.detachedHead=false clone -q --depth 1 --branch "$3" "$2" "$SRC/$1"
  fi
  local have; have="$(git -C "$SRC/$1" rev-parse HEAD)"
  if [ "$have" != "$4" ]; then echo "$1: expected $4 ($3), found $have" >&2; exit 1; fi
  echo "$1 $3 ok"
}
get pixman   https://gitlab.freedesktop.org/pixman/pixman.git     pixman-0.42.2 37216a32839f59e8dcaa4c3951b3fcfc3f07852c
get freetype https://gitlab.freedesktop.org/freetype/freetype.git VER-2-13-3    42608f77f20749dd6ddc9e0536788eaad70ea4b5
get ogg      https://github.com/xiph/ogg.git                      v1.3.5        e1774cd77f471443541596e09078e78fdc342e4f
get vorbis   https://github.com/xiph/vorbis.git                   v1.3.7        0657aee69dec8508a0011f47f3b69d7538e9d262
get mimalloc https://github.com/microsoft/mimalloc.git            v3.7.2        d152301e379fd5040408a9a1f60b4b0db9811ab4
# our patches (PS4 port of mimalloc's Unix layer), applied to a clean tree each time
HERE="$(cd "$(dirname "$0")/.." && pwd)"
git -C "$SRC/mimalloc" checkout -q -- .
for p in "$HERE"/patches/mimalloc/*.patch; do git -C "$SRC/mimalloc" apply "$p"; done
echo "mimalloc patches applied"
