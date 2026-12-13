#!/bin/sh
# scripts/build-jsc.sh: JSC builds its JIT sources as an object library (JavaScriptCoreJIT) that only its
# executables link. Packs those objects into <build>/lib/libJavaScriptCoreJIT.a, so the trial links
# plain archives (spike/CMakeLists.txt, MVMZ_JSC_DIR).   jit-archive.sh <JSC build dir> [ar]
set -e
B=${1:?JSC build dir}; AR=${2:-ar}
LIST=$(find "$B/Source/JavaScriptCore/CMakeFiles/JavaScriptCoreJIT.dir" -name "*.o" | sort)
[ -n "$LIST" ] || { echo "no JavaScriptCoreJIT objects in $B" >&2; exit 1; }
rm -f "$B/lib/libJavaScriptCoreJIT.a"
"$AR" rcs "$B/lib/libJavaScriptCoreJIT.a" $LIST
echo "$B/lib/libJavaScriptCoreJIT.a: $(echo "$LIST" | wc -l) objects"
