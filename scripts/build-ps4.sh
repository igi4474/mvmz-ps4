#!/usr/bin/env bash
# Configures and builds the PS4 targets with the OpenOrbis/PacBrew toolchain into build-ps4/,
# then makes the eboot.bin files (fself): build-ps4/eboot.bin from the app (mvmz_app, the runtime)
# and build-ps4/spike/eboot.bin from the Phase 1 spike app.
# usage: scripts/build-ps4.sh [--jsc] [cmake args...]
#   --jsc: also JavaScriptCore (scripts/build-jsc.sh ps4, from `scripts/fetch-deps.sh --jsc`; the
#          first build takes long, later ones only rebuild what changed) and the JSC trial
set -euo pipefail
HERE="$(cd "$(dirname "$0")/.." && pwd)"
OO="${OPENORBIS:-/opt/pacbrew/ps4/openorbis}"
B="$HERE/build-ps4"
# the source folder (cmake/deps.cmake reads it from the environment): absolute, as the build runs elsewhere
if [ -n "${MVMZ_DEPS_SRC:-}" ]; then MVMZ_DEPS_SRC="$(cd "$MVMZ_DEPS_SRC" && pwd)"; export MVMZ_DEPS_SRC; fi
# SDL2 (scripts/build-deps-ps4.sh) on the first build
[ -f "$HERE/build-ps4-deps/lib/libSDL2.a" ] || "$HERE/scripts/build-deps-ps4.sh"
if [ "${1:-}" = --jsc ]; then
  shift
  "$HERE/scripts/build-jsc.sh" ps4
  JB="${MVMZ_JSC_BUILD:-$HERE/build-jsc-ps4}"
  set -- -DMVMZ_JSC_DIR="$JB/jsc" -DMVMZ_LIBCXX="$JB/libcxx" -DMVMZ_LIBUNWIND="$JB/libunwind" -DMVMZ_ICU="$JB/icu" "$@"
fi
cmake -S "$HERE" -B "$B" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$OO/cmake/ps4.cmake" -DCMAKE_BUILD_TYPE=Release "$@" > /dev/null
ninja -C "$B"
# create-fself writes eboot.bin into the current directory. The authinfo is the one OpenOrbis'
# piglet sample and mkxp-z-ps4 use: without it Piglet's eglGetDisplay fails ("Could not get EGL
# display", first PS4 run 2026-12-10).
AUTHINFO=000000000000000000000000001C004000FF000000000080000000000000000000000000000000000000008000400040000000000000008000000000000000080040FFFF000000F000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000000
fself() {   # fself <dir> <elf>
  (cd "$1" && OO_PS4_TOOLCHAIN="$OO" "$OO/bin/create-fself" -in="$2" -out="$2.oelf" --eboot eboot.bin --paid 0x3800000000000035 \
    --authinfo "$AUTHINFO" > /dev/null)
  ls -la "$1/eboot.bin"
}
fself "$B" mvmz_app
fself "$B/spike" spike_app
# JSC trial (configured with -DMVMZ_JSC_DIR): its own eboot folder
if [ -f "$B/spike/jsc_trial" ]; then mkdir -p "$B/spike/jsc"; cp "$B/spike/jsc_trial" "$B/spike/jsc/"; fself "$B/spike/jsc" jsc_trial; fi
# the app on JSC (make-pkg.sh app-jsc)
if [ -f "$B/spike/mvmz_app_jsc" ]; then mkdir -p "$B/jsc-app"; cp "$B/spike/mvmz_app_jsc" "$B/jsc-app/"; fself "$B/jsc-app" mvmz_app_jsc; fi
