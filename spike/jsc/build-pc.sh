#!/bin/sh
# JSC trial (docs/JSC-STUDY.md §11): links spike/jsc/jsc_headless.c on the PC against a JSCOnly build.
#   spike/jsc/build-pc.sh <JSCOnly build dir> [out]
# The JSCOnly build is made outside the repo (static, Release, PORT=JSCOnly); build-pc must exist for
# the host and QuickJS libraries (strres runs its sandbox on QuickJS).
set -e
J=${1:?JSCOnly build dir}; OUT=${2:-build-pc/spike/jsc_headless}
R=$(cd "$(dirname "$0")/../.." && pwd)
OBJS=$(grep -A4 "^build bin/jsc:" "$J/build.ninja" | grep -oE "LINK_LIBRARIES = .*" | tr ' ' '\n' | grep "JavaScriptCoreJIT.*\.o$" | sed "s|^|$J/|")
clang -O2 -c -ffile-prefix-map="$HOME"=/build -I"$J/JavaScriptCore/Headers" -I"$R/src" -I"$R/build-pc/_deps" \
    -o "$OUT.o" "$R/spike/jsc/jsc_headless.c"
clang++ -o "$OUT" "$OUT.o" $OBJS "$J/lib/libJavaScriptCore.a" "$J/lib/libWTF.a" "$J/lib/libbmalloc.a" \
    "$R/build-pc/libmvmz_host.a" "$R/build-pc/libquickjs.a" -licui18n -licuuc -licudata -latomic -ldl -lpthread -lm \
    -Wl,--gc-sections
echo "built $OUT"
