#!/usr/bin/env bash
# Configures and builds the PS4 targets with the OpenOrbis/PacBrew toolchain into build-ps4/,
# then makes eboot.bin (fself) from the spike app.
# usage: scripts/build-ps4.sh [cmake args...]
set -euo pipefail
HERE="$(cd "$(dirname "$0")/.." && pwd)"
OO="${OPENORBIS:-/opt/pacbrew/ps4/openorbis}"
B="$HERE/build-ps4"
cmake -S "$HERE" -B "$B" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$OO/cmake/ps4.cmake" -DCMAKE_BUILD_TYPE=Release "$@" > /dev/null
ninja -C "$B"
cd "$B/spike"
# create-fself writes eboot.bin into the current directory
OO_PS4_TOOLCHAIN="$OO" "$OO/bin/create-fself" -in=spike_app -out=spike_app.oelf --eboot eboot.bin --paid 0x3800000000000035 > /dev/null
ls -la "$B/spike/eboot.bin"
