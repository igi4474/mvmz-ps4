#!/bin/sh
# Rebuilds tests/api/fixture/audio/tone.ogg and chained.ogg (see make-tone.c). Needs the sources fetched by
# scripts/fetch-deps.sh and the PC build's generated ogg config_types.h (build-pc).
set -e
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
SRC=${MVMZ_DEPS_SRC:-$HOME/ps4/src/mvmz-deps}
OUT=${TMPDIR:-/tmp}/mvmz-make-tone
mkdir -p "$OUT"
V=$SRC/vorbis/lib
cc -O2 -ffile-prefix-map="$HOME"=/build -o "$OUT/make-tone" "$ROOT/tests/tools/make-tone.c" \
  -I"$SRC/vorbis/include" -I"$SRC/ogg/include" -I"$ROOT/build-pc/deps-gen/ogg" -I"$V" \
  "$V"/analysis.c "$V"/bitrate.c "$V"/block.c "$V"/codebook.c "$V"/envelope.c "$V"/floor0.c "$V"/floor1.c \
  "$V"/info.c "$V"/lookup.c "$V"/lpc.c "$V"/lsp.c "$V"/mapping0.c "$V"/mdct.c "$V"/psy.c "$V"/registry.c \
  "$V"/res0.c "$V"/sharedbook.c "$V"/smallft.c "$V"/synthesis.c "$V"/vorbisenc.c "$V"/window.c \
  "$SRC/ogg/src/bitwise.c" "$SRC/ogg/src/framing.c" -lm
mkdir -p "$ROOT/tests/api/fixture/audio"
"$OUT/make-tone" "$ROOT/tests/api/fixture/audio/tone.ogg" "$ROOT/tests/api/fixture/audio/chained.ogg"
ls -l "$ROOT/tests/api/fixture/audio/tone.ogg" "$ROOT/tests/api/fixture/audio/chained.ogg"
