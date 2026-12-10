#!/usr/bin/env bash
# Builds the PC headless tools with differently optimised QuickJS builds (clang 18, the compiler the
# PS4 build uses) and runs Octane plus the headless games with each, to pick the PS4 build flags.
# PGO is trained on Octane + mz-visu only, so mv-yep and mz-plain show whether it carries over.
#   scripts/qjs-variants.sh <out dir> [variant ...]     variants: o2 o3 lto pgo o3-lto-pgo (quickjs-ng), ng, bellard
# o2..o3-lto-pgo are flag variants of quickjs-ng (PGO trained on it); ng / bellard = that engine at -O2.
# Needs $MVMZ_WORK (default ../mvmz-research) with bench/octane and games/{mv-yep,mz-visu,mz-plain}.
# Results: <out dir>/<variant>/*.log and a summary on stdout.
set -euo pipefail
HERE="$(cd "$(dirname "$0")/.." && pwd)"
WORK="${MVMZ_WORK:-$HERE/../mvmz-research}"
OUT="$(mkdir -p "$1" && cd "$1" && pwd)"
shift
if [ $# -eq 0 ]; then VARIANTS=(o2 o3 lto pgo o3-lto-pgo); else VARIANTS=("$@"); fi
OCTANE="$WORK/bench/octane"
GAMES=(mv-yep mz-visu mz-plain)
PROF="$OUT/pgo.profdata"

build() {   # build <dir> <cmake args...>
  local b="$1"; shift
  cmake -S "$HERE" -B "$b" -G Ninja -DCMAKE_C_COMPILER=clang-18 -DCMAKE_BUILD_TYPE=Release "$@" > /dev/null
  ninja -C "$b" jsbench headless > /dev/null
}

if [[ " ${VARIANTS[*]} " == *pgo* ]] && [ ! -f "$PROF" ]; then
  echo "== PGO training build"
  build "$OUT/build-pgo-gen" -DMVMZ_JS_ENGINE=ng -DMVMZ_PGO_GEN=ON
  rm -rf "$OUT/profraw" && mkdir -p "$OUT/profraw"
  export LLVM_PROFILE_FILE="$OUT/profraw/%p.profraw"
  "$OUT/build-pgo-gen/spike/jsbench" "$OCTANE" > "$OUT/pgo-train-octane.log" 2>&1
  "$OUT/build-pgo-gen/spike/headless" "$WORK/games/mz-visu" "$HERE/spike/headless" > "$OUT/pgo-train-mz-visu.log" 2>&1
  unset LLVM_PROFILE_FILE
  llvm-profdata merge -o "$PROF" "$OUT"/profraw/*.profraw
fi

for v in "${VARIANTS[@]}"; do
  case "$v" in
    o2) args=(-DMVMZ_JS_ENGINE=ng -DMVMZ_QJS_OPT=-O2) ;;
    o3) args=(-DMVMZ_JS_ENGINE=ng -DMVMZ_QJS_OPT=-O3) ;;
    lto) args=(-DMVMZ_JS_ENGINE=ng -DMVMZ_QJS_OPT=-O2 -DMVMZ_LTO=ON) ;;
    pgo) args=(-DMVMZ_JS_ENGINE=ng -DMVMZ_QJS_OPT=-O2 -DMVMZ_PGO_USE="$PROF") ;;
    o3-lto-pgo) args=(-DMVMZ_JS_ENGINE=ng -DMVMZ_QJS_OPT=-O3 -DMVMZ_LTO=ON -DMVMZ_PGO_USE="$PROF") ;;
    bellard) args=(-DMVMZ_QJS_OPT=-O2 -DMVMZ_JS_ENGINE=bellard) ;;
    ng) args=(-DMVMZ_QJS_OPT=-O2 -DMVMZ_JS_ENGINE=ng) ;;
    *) echo "unknown variant $v"; exit 2 ;;
  esac
  echo "== $v"
  build "$OUT/build-$v" "${args[@]}"
  mkdir -p "$OUT/$v"
  "$OUT/build-$v/spike/jsbench" "$OCTANE" > "$OUT/$v/octane.log" 2>&1 || true
  grep -a "geometric mean" "$OUT/$v/octane.log" | sed 's/^<mvmz> /  /'
  for g in "${GAMES[@]}"; do
    "$OUT/build-$v/spike/headless" "$WORK/games/$g" "$HERE/spike/headless" > "$OUT/$v/$g.log" 2>&1 || true
    awk -v g="$g" '/PHASE (title|map|menu|battle) /{printf "  %-9s %-7s mean %s p99 %s\n", g, $3, $7, $13}' "$OUT/$v/$g.log"
  done
done
