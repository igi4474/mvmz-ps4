#!/bin/sh
# JSC trial: JavaScriptCore (JSCOnly port, all JIT tiers, static) for the PS4 with the OpenOrbis
# clang, libc++ 18 (build-libcxx-ps4.sh) and PacBrew's ICU. WebKit sources are fetched outside the
# repo (tag webkitgtk-2.54.4); spike/jsc/patches/webkit-*.patch are applied to them. System malloc:
# libpas (bmalloc's allocator) is enabled only for Linux, Darwin, Windows and the PlayStation port;
# the first numbers are with the slower system malloc, so they can only understate JSC.
#   spike/jsc/build-jsc-ps4.sh <webkit dir> <build dir> <libc++ install dir> [ninja target]
set -e
SRC=${1:?webkit}; B=${2:?build dir}; X=${3:?libc++ dir}; T=${4:-JavaScriptCore JavaScriptCoreJIT}
X=$(cd "$X" && pwd)
HERE=$(cd "$(dirname "$0")" && pwd)
OO=${OPENORBIS:-/opt/pacbrew/ps4/openorbis}
RUBY=${RUBY:-$(command -v ruby || echo "$HOME/ps4/tools/hostruby/bin/ruby")}
for p in "$HERE"/patches/webkit-*.patch; do
    [ -f "$p" ] || continue
    git -C "$SRC" apply --check "$p" 2>/dev/null && git -C "$SRC" apply "$p"
done
export MVMZ_LIBCXX="$X"
PATH=$(dirname "$RUBY"):$PATH cmake -S "$SRC" -B "$B" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$HERE/ps4-toolchain.cmake" \
    -DCMAKE_BUILD_TYPE=Release -DPORT=JSCOnly -DENABLE_STATIC_JSC=ON -DDEVELOPER_MODE=OFF \
    -DENABLE_REMOTE_INSPECTOR=OFF -DENABLE_RESOURCE_USAGE=OFF -DENABLE_SAMPLING_PROFILER=OFF \
    -DUSE_LIBBACKTRACE=OFF -DENABLE_JOURNALD_LOG=OFF -DUSE_SYSTEM_MALLOC=ON \
    -DICU_ROOT="$OO/usr" -DRUBY_EXECUTABLE="$RUBY" -DPERL_EXECUTABLE=/usr/bin/perl -DPython_EXECUTABLE=/usr/bin/python3
PATH=$(dirname "$RUBY"):$PATH ninja -C "$B" $T
"$HERE/jit-archive.sh" "$B" "$OO/bin/llvm-ar"
