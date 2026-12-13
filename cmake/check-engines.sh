#!/bin/sh
# The PS4 app with both engines (src/js/engine.h) links QuickJS's runtime (the mvmz_runtime archive)
# and JSC's (objects compiled with MVMZ_JS_JSC, renamed in the headers). A global symbol both define
# would make the linker pick the object's copy for every caller, without an error: this fails the
# build instead.
#   cmake/check-engines.sh <libmvmz_runtime.a> <JSC objects...>
set -eu
NM=${NM:-llvm-nm}
command -v "$NM" > /dev/null 2>&1 || NM=nm
lib=$1
shift
defs() { "$NM" --defined-only -g "$@" 2> /dev/null | awk 'NF == 3 && $2 ~ /[TDBRCVW]/ {print $3}' | sort -u; }
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
defs "$lib" > "$tmp/qjs"
defs "$@" > "$tmp/jsc"
both=$(comm -12 "$tmp/qjs" "$tmp/jsc" | tr '\n' ' ')
if [ -n "$both" ]; then
  echo "check-engines: defined by both engine copies (rename the JSC one in its header): $both" >&2
  exit 1
fi
