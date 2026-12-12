#!/bin/bash
# Engine comparison (DESIGN 7, risk 1): mz-bench.js in every host, one run at a time, REPS times each.
#   tools/bench/run-all.sh <game> <outdir> [reps]
# Writes <outdir>/results.jsonl (one RESULT per run) and the logs; then: node tools/bench/summary.mjs <outdir>
set -u
GAME=$(readlink -f "$1"); OUT=$2; REPS=${3:-2}
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
mkdir -p "$OUT"
. "$ROOT/tools/tracer/env.sh"
export PLAYWRIGHT_SKIP_VALIDATE_HOST_REQUIREMENTS=1   # WebKit runs on locally extracted libraries
run() {   # name, command...
  local name=$1; shift
  echo "== $name $(date +%T)"
  "$@" > "$OUT/$name.log" 2>&1
  local line; line=$(grep -m1 -E '^(RESULT|<mvmz> BENCH) ' "$OUT/$name.log" | sed -E 's/^(RESULT|<mvmz> BENCH) //')
  [ -n "$line" ] || line='{"error":"no result"}'
  echo "$line" | NAME=$name node -e 'let s="";process.stdin.on("data",d=>s+=d).on("end",()=>{const r=JSON.parse(s);r.run=process.env.NAME;console.log(JSON.stringify(r))})' >> "$OUT/results.jsonl"
}
B="node $ROOT/tools/bench/bench-chromium.mjs --game $GAME --gl-time --timeout 1500"
for i in $(seq 1 "$REPS"); do
  run "mvmz-$i" env DISPLAY= MVMZ_GL_TIME=1 "$ROOT/build-pc/mvmz" --virtual-clock --frames 20000 --test "$ROOT/tools/bench/mz-bench.js" "$GAME"
  run "chromium-$i" $B
  run "chromium-jitless-$i" $B --jitless
  run "webkit-$i" $B --browser webkit
  run "webkit-nojit-$i" $B --browser webkit --jitless
done
echo "== done $(date +%T)"
