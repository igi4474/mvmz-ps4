#!/usr/bin/env bash
# Fetches the C libraries the runtime compiles from source (both PC and PS4, cmake/deps.cmake) at
# pinned commits into $MVMZ_DEPS_SRC (default ~/ps4/src/mvmz-deps). Licences: THIRD_PARTY_NOTICES.md.
#   scripts/fetch-deps.sh          the runtime's libraries
#   scripts/fetch-deps.sh --jsc    also JavaScriptCore's sources (WebKit, LLVM's libc++, ICU; about
#                                  600 MB), built by scripts/build-jsc.sh
# Our patches are applied to a clean tree each time (patches/<component>/*.patch, in order).
# A release's source archive (scripts/make-source-archive.sh) holds these trees without git: each
# has a .mvmz-pin file with its commit, checked here instead, and is patched once (.mvmz-patched).
set -euo pipefail
SRC="${MVMZ_DEPS_SRC:-$HOME/ps4/src/mvmz-deps}"
JSC=0
[ "${1:-}" = --jsc ] && JSC=1
mkdir -p "$SRC"
SRC="$(cd "$SRC" && pwd)"
from_archive() {  # name commit: true if $SRC/name is an archived tree of that commit
  [ -f "$SRC/$1/.mvmz-pin" ] || return 1
  [ "$(cat "$SRC/$1/.mvmz-pin")" = "$2" ] || { echo "$1: archived tree is not $2" >&2; exit 1; }
  echo "$1 (from the source archive) ok"
}
get() {  # name url tag commit
  from_archive "$1" "$4" && return
  if [ ! -d "$SRC/$1/.git" ]; then
    git -c advice.detachedHead=false clone -q --depth 1 --branch "$3" "$2" "$SRC/$1"
  fi
  local have; have="$(git -C "$SRC/$1" rev-parse HEAD)"
  if [ "$have" != "$4" ]; then echo "$1: expected $4 ($3), found $have" >&2; exit 1; fi
  echo "$1 $3 ok"
}
get pixman   https://gitlab.freedesktop.org/pixman/pixman.git     pixman-0.42.2 37216a32839f59e8dcaa4c3951b3fcfc3f07852c
get freetype https://gitlab.freedesktop.org/freetype/freetype.git VER-2-13-3    42608f77f20749dd6ddc9e0536788eaad70ea4b5
get ogg      https://github.com/xiph/ogg.git                      v1.3.5        e1774cd77f471443541596e09078e78fdc342e4f
get vorbis   https://github.com/xiph/vorbis.git                   v1.3.7        0657aee69dec8508a0011f47f3b69d7538e9d262
get mimalloc https://github.com/microsoft/mimalloc.git            v3.7.2        d152301e379fd5040408a9a1f60b4b0db9811ab4
HERE="$(cd "$(dirname "$0")/.." && pwd)"
patch_tree() {  # dir patch-folder: reset the tree, apply our patches in order
  if [ -f "$1/.mvmz-pin" ]; then   # archived tree: patched once
    if [ ! -f "$1/.mvmz-patched" ]; then
      for p in "$2"/*.patch; do patch -s -p1 -d "$1" < "$p"; done
      touch "$1/.mvmz-patched"
    fi
    echo "$(basename "$1"): patches applied (archived tree)"
    return
  fi
  # already done (same patches, tree unchanged since): left alone, so file times do not change and
  # builds do not start over
  local key; key="$(cat "$2"/*.patch | sha256sum | cut -c1-16)"
  if [ -f "$1/.git/mvmz-patched" ] && [ "$(cat "$1/.git/mvmz-patched")" = "$key $(git -C "$1" diff HEAD | sha256sum | cut -c1-16)" ]; then
    echo "$(basename "$1"): patches already applied"
    return
  fi
  git -C "$1" checkout -q -- .
  for p in "$2"/*.patch; do git -C "$1" apply "$p"; done
  echo "$key $(git -C "$1" diff HEAD | sha256sum | cut -c1-16)" > "$1/.git/mvmz-patched"
  echo "$(basename "$1"): $(ls "$2"/*.patch | wc -l) patches applied"
}
# PS4 port of mimalloc's Unix layer
patch_tree "$SRC/mimalloc" "$HERE/patches/mimalloc"
[ "$JSC" = 1 ] || exit 0

# ---- JavaScriptCore (docs/JSC-STUDY.md §14): only the parts of the trees the build reads
get_sparse() {  # name url tag commit paths...
  local name=$1 url=$2 tag=$3 commit=$4; shift 4
  from_archive "$name" "$commit" && return
  if [ ! -d "$SRC/$name/.git" ]; then
    git -c advice.detachedHead=false clone -q --filter=blob:none --no-checkout --depth 1 --branch "$tag" "$url" "$SRC/$name"
    git -C "$SRC/$name" sparse-checkout set --no-cone "$@"
    git -C "$SRC/$name" checkout -q
  fi
  local have; have="$(git -C "$SRC/$name" rev-parse HEAD)"
  if [ "$have" != "$commit" ]; then echo "$name: expected $commit ($tag), found $have" >&2; exit 1; fi
  echo "$name $tag ok"
}
get_sparse webkit https://github.com/WebKit/WebKit webkitgtk-2.54.4 9b6e0c31940db29942cba5889f6ec84a1b3360cc \
  /CMakeLists.txt /Source/CMakeLists.txt /Source/cmake/ /Source/JavaScriptCore/ /Source/WTF/ /Source/bmalloc/ \
  /Source/ThirdParty/unifdef/ /Tools/CMakeLists.txt /Tools/Scripts/
get_sparse llvm-project https://github.com/llvm/llvm-project llvmorg-18.1.3 c13b7485b87909fcf739f62cfa382b55407433c0 \
  /runtimes/ /libcxx/ /libcxxabi/ /libunwind/ /cmake/ /llvm/cmake/ /llvm/utils/llvm-lit/ /llvm/utils/lit/
patch_tree "$SRC/webkit" "$HERE/patches/webkit"
patch_tree "$SRC/llvm-project" "$HERE/patches/libcxx"
# ICU 78.3: the release archives (sources, and the data in source form for the filter), SHA-512
# as published with the release (SHASUM512.txt)
ICU="$SRC/icu-78.3"
mkdir -p "$ICU"
fetch_file() {  # file sha512
  [ -f "$ICU/$1" ] || curl -fsSL -o "$ICU/$1" "https://github.com/unicode-org/icu/releases/download/release-78.3/$1"
  echo "$2  $ICU/$1" | sha512sum -c --quiet - || { echo "$1: SHA-512 mismatch" >&2; exit 1; }
  echo "$1 ok"
}
fetch_file icu4c-78.3-sources.tgz 04a49455e1489030c520a4bfd2664fa2171e7938d08f2acdbbcb1fda976639fd8b1f0704f2eec89ba59a7b6d118ceaab6ec5a096e40d9085a0895d91ce225245
fetch_file icu4c-78.3-data.zip d584523acb319be1e05489469cda580fb2929f0950c176a59244ef6565faf44f3506fd25d145dce6d8b57be3ff432af033e9ea6d324d2d3538944c5313edf327
