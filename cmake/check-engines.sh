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
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
# nm's own failure (a missing file, a bad tool) fails the check: an empty list would pass it
defs() {
  out=$1
  shift
  if ! "$NM" --defined-only -g "$@" > "$tmp/nm.out" 2> "$tmp/nm.err"; then
    echo "check-engines: $NM failed: $(cat "$tmp/nm.err")" >&2
    exit 1
  fi
  awk 'NF == 3 && $2 ~ /[TDBRCVW]/ {print $3}' "$tmp/nm.out" | sort -u > "$out"
  if [ ! -s "$out" ]; then
    echo "check-engines: no symbols defined in $*" >&2
    exit 1
  fi
}
defs "$tmp/qjs" "$lib"
defs "$tmp/jsc" "$@"
both=$(comm -12 "$tmp/qjs" "$tmp/jsc" | tr '\n' ' ')
if [ -n "$both" ]; then
  echo "check-engines: defined by both engine copies (rename the JSC one in its header): $both" >&2
  exit 1
fi
