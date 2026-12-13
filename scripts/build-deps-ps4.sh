#!/usr/bin/env bash
# Builds the PS4 dependencies that mvmz-ps4 links from source into build-ps4-deps/ (git-ignored),
# with -ffile-prefix-map so no local paths end up in the eboot. The shared toolchain in
# /opt/pacbrew is left untouched.
#   SDL2: PacBrew's PS4 port at the commit easyrpg-ps4 / mkxp-z-ps4 use, plus easyrpg-ps4's build
#         fix for newer clang (patches/sdl2), and a hint for Piglet's config field 0x5C (perhaps
#         the display buffer count; launch.txt "pgl-buffers N").
set -euo pipefail
HERE="$(cd "$(dirname "$0")/.." && pwd)"
OO="${OPENORBIS:-/opt/pacbrew/ps4/openorbis}"
SRC="${MVMZ_DEPS_SRC:-$HOME/ps4/src/mvmz-deps}"
P="$HERE/build-ps4-deps"
LOG="$P/logs"
mkdir -p "$SRC" "$P" "$LOG"
SRC="$(cd "$SRC" && pwd)"
MAP="-ffile-prefix-map=$HOME=/build"

SDL2_COMMIT=bf797a5315c7dbc0757d8ae7228e2dff1bf370cb
if [ -f "$SRC/SDL2/.mvmz-pin" ]; then
  # a release's source archive (scripts/make-source-archive.sh): no git, patched once
  [ "$(cat "$SRC/SDL2/.mvmz-pin")" = "$SDL2_COMMIT" ] || { echo "SDL2: archived tree is not $SDL2_COMMIT" >&2; exit 1; }
  if [ ! -f "$SRC/SDL2/.mvmz-patched" ]; then
    for p in "$HERE"/patches/sdl2/*.patch; do patch -s -p1 -d "$SRC/SDL2" < "$p"; done
    touch "$SRC/SDL2/.mvmz-patched"
  fi
else
  if [ ! -d "$SRC/SDL2" ]; then
    git clone -q https://github.com/PacBrew/SDL "$SRC/SDL2"
  fi
  git -C "$SRC/SDL2" checkout -q "$SDL2_COMMIT"
  git -C "$SRC/SDL2" checkout -q -- .
  for p in "$HERE"/patches/sdl2/*.patch; do git -C "$SRC/SDL2" apply "$p"; done
fi
rm -rf "$SRC/SDL2/build-mvmz"
# CFLAGS from the environment are added to the toolchain's own flags (setting CMAKE_C_FLAGS would
# replace them, include paths included)
CFLAGS="$MAP" CXXFLAGS="$MAP" cmake -S "$SRC/SDL2" -B "$SRC/SDL2/build-mvmz" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$OO/cmake/ps4.cmake" \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$P" -DBUILD_SHARED_LIBS=OFF -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
  > "$LOG/sdl2-cfg.log" 2>&1 || { echo "SDL2 configure failed, see $LOG/sdl2-cfg.log"; exit 1; }
ninja -C "$SRC/SDL2/build-mvmz" > "$LOG/sdl2-build.log" 2>&1 || { echo "SDL2 build failed, see $LOG/sdl2-build.log"; exit 1; }
ninja -C "$SRC/SDL2/build-mvmz" install > "$LOG/sdl2-install.log" 2>&1
echo "SDL2 -> $P/lib/libSDL2.a ($(strings -a "$P/lib/libSDL2.a" | grep -c "$HOME") local paths)"
