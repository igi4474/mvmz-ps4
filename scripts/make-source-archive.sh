#!/usr/bin/env bash
# The complete source of a release (docs/JSC-STUDY.md §14.1), to attach to its GitHub release next
# to the pkg: this repository at the release's commit, every third-party source the PS4 build
# compiles exactly as the build fetches it (pinned commits, release archives with their hashes,
# without our patches: those are in the repository's patches/), and SOURCES.md.
#   scripts/make-source-archive.sh <version> [git ref]   -> out/mvmz-ps4-<version>-sources.tar.xz
#        (ref: the tag v<version> if there is one, else HEAD)
#   scripts/make-source-archive.sh --check <archive>     unpacks it into a new folder and builds the
#        PS4 app and the JSC trial from it, without network (run once per release)
# Needs the sources fetched (scripts/fetch-deps.sh --jsc, scripts/build-deps-ps4.sh).
set -euo pipefail
HERE="$(cd "$(dirname "$0")/.." && pwd)"
SRC="${MVMZ_DEPS_SRC:-$HOME/ps4/src/mvmz-deps}"

if [ "${1:-}" = --check ]; then
  A="$(cd "$(dirname "${2:?archive}")" && pwd)/$(basename "$2")"
  W="$(mktemp -d "${TMPDIR:-/tmp}/mvmz-src-check.XXXXXX")"
  echo "unpacking into $W"
  tar --no-same-owner -xJf "$A" -C "$W"
  R="$(echo "$W"/mvmz-ps4-*-sources)"
  export MVMZ_DEPS_SRC="$R/deps"
  # git is only used for `git apply`-free paths here: the archived trees have no .git
  (cd "$R/mvmz-ps4" && scripts/fetch-deps.sh --jsc && scripts/build-deps-ps4.sh && scripts/build-ps4.sh --jsc)
  ls -la "$R/mvmz-ps4/build-ps4/eboot.bin" "$R/mvmz-ps4/build-ps4/spike/jsc/eboot.bin"
  echo "source archive check: built from $A in $R"
  exit 0
fi

VERSION="${1:?version}"
if [ -n "${2:-}" ]; then REF="$2"
elif git -C "$HERE" rev-parse -q --verify "refs/tags/v$VERSION" > /dev/null; then REF="v$VERSION"
else REF=HEAD; fi
COMMIT="$(git -C "$HERE" rev-parse "$REF^{commit}")"
if [ "$REF" = HEAD ] && [ -n "$(git -C "$HERE" status --porcelain --untracked-files=no)" ]; then
  echo "note: uncommitted changes are not in the archive (it holds $COMMIT)" >&2
fi
NAME="mvmz-ps4-$VERSION-sources"
OUT="$HERE/out"
W="$(mktemp -d "${TMPDIR:-/tmp}/mvmz-src.XXXXXX")"
trap 'rm -rf "$W"' EXIT
D="$W/$NAME"
mkdir -p "$D/deps" "$OUT"

git -C "$HERE" archive --format=tar --prefix=mvmz-ps4/ "$COMMIT" | tar -x -C "$D"

# tree <name> <commit> [paths...]: the pinned commit's files (only the given paths for the sparse
# trees), as git stores them: unpatched, no .git; .mvmz-pin tells the build scripts the commit
tree() {
  local name=$1 commit=$2; shift 2
  [ -d "$SRC/$name/.git" ] || { echo "$SRC/$name missing: fetch the sources first" >&2; exit 1; }
  mkdir -p "$D/deps/$name"
  # attributes from the checkout: in the sparse partial clones (WebKit, LLVM) reading them from the
  # commit fetches every folder's .gitattributes from the network, one by one
  git -C "$SRC/$name" archive --worktree-attributes --format=tar "$commit" -- "$@" | tar -x -C "$D/deps/$name"
  echo "$commit" > "$D/deps/$name/.mvmz-pin"
  echo "$name $(du -sh "$D/deps/$name" | cut -f1)"
}
# the pins of scripts/fetch-deps.sh and scripts/build-deps-ps4.sh, read from the archived scripts
pin() { command grep -E "^get(_sparse)? +$1 " "$D/mvmz-ps4/scripts/fetch-deps.sh" | awk '{print $5}'; }
for n in pixman freetype ogg vorbis mimalloc; do tree "$n" "$(pin "$n")"; done
SDL2_COMMIT="$(command grep -E '^SDL2_COMMIT=' "$D/mvmz-ps4/scripts/build-deps-ps4.sh" | cut -d= -f2)"
tree SDL2 "$SDL2_COMMIT"
# the sparse trees: the paths fetch-deps.sh checks out
sparse_paths() {
  awk -v n="$1" '$1=="get_sparse" && $2==n {on=1} on {print} on && !/\\$/ {exit}' "$D/mvmz-ps4/scripts/fetch-deps.sh" \
    | tr ' ' '\n' | command grep '^/' | sed -e 's#^/##' -e 's#/$##'
}
mapfile -t WK < <(sparse_paths webkit)
mapfile -t LL < <(sparse_paths llvm-project)
tree webkit "$(pin webkit)" "${WK[@]}"
tree llvm-project "$(pin llvm-project)" "${LL[@]}"
mkdir -p "$D/deps/icu-78.3"
cp "$SRC/icu-78.3/icu4c-78.3-sources.tgz" "$SRC/icu-78.3/icu4c-78.3-data.zip" "$D/deps/icu-78.3/"
ICU_SHA="$(cd "$D/deps/icu-78.3" && sha256sum icu4c-78.3-sources.tgz icu4c-78.3-data.zip)"

patches() { (cd "$D/mvmz-ps4" && ls patches/"$1"/*.patch 2>/dev/null | sed 's/^/`/; s/$/`/' | paste -sd, - | sed 's/,/, /g') || true; }
cat > "$D/SOURCES.md" <<EOF
# mvmz-ps4 $VERSION: complete corresponding source

mvmz-ps4 is licensed under GPL-3.0-or-later (\`mvmz-ps4/LICENSE\`); the licences of its
components are in \`mvmz-ps4/THIRD_PARTY_NOTICES.md\` and in each component's own folder. This
archive holds everything the release's PS4 package was built from:

- \`mvmz-ps4/\`: the repository at commit $COMMIT, with the build scripts and our patches
  (\`patches/<component>/\`, applied in order by the build).
- \`deps/<component>/\`: each third-party source exactly as the build fetches it, unpatched.
  Git trees hold the pinned commit's files (\`.mvmz-pin\` is the commit); WebKit and LLVM only the
  folders the build uses.

| component | upstream | pin | licence | our patches |
|---|---|---|---|---|
| JavaScriptCore, WTF, bmalloc (WebKit) | https://github.com/WebKit/WebKit | tag webkitgtk-2.54.4, commit $(pin webkit) | BSD-2-Clause and LGPL-2.0/2.1-or-later (see THIRD_PARTY_NOTICES.md) | $(patches webkit) |
| libc++, libc++abi (LLVM) | https://github.com/llvm/llvm-project | tag llvmorg-18.1.3, commit $(pin llvm-project) | Apache-2.0 WITH LLVM-exception | $(patches libcxx) |
| ICU 4C 78.3 | https://github.com/unicode-org/icu/releases/tag/release-78.3 | release archives, SHA-256 below | Unicode-3.0 | none (data trimmed by \`cmake/jsc/icu-filter.json\`) |
| mimalloc 3.7.2 | https://github.com/microsoft/mimalloc | tag v3.7.2, commit $(pin mimalloc) | MIT | $(patches mimalloc) |
| SDL2 (PacBrew PS4 port) | https://github.com/PacBrew/SDL | commit $SDL2_COMMIT | zlib | $(patches sdl2) |
| pixman 0.42.2 | https://gitlab.freedesktop.org/pixman/pixman | commit $(pin pixman) | MIT | none |
| FreeType 2.13.3 | https://gitlab.freedesktop.org/freetype/freetype | commit $(pin freetype) | FTL | none |
| libogg 1.3.5 | https://github.com/xiph/ogg | commit $(pin ogg) | BSD-3-Clause | none |
| libvorbis 1.3.7 | https://github.com/xiph/vorbis | commit $(pin vorbis) | BSD-3-Clause | none |
| QuickJS, stb, Khronos headers | see THIRD_PARTY_NOTICES.md | in \`mvmz-ps4/third_party/\` | MIT and others | \`patches/quickjs-bellard\` |

ICU release archives (SHA-256):

\`\`\`
$ICU_SHA
\`\`\`

## Building the package from this archive

Tools: the OpenOrbis PS4 toolchain with PacBrew (clang 18, its libc, libkernel stubs and
compiler runtime are linked from there; not included here), cmake, ninja, the host clang,
python3, perl, ruby, patch. No network is needed.

\`\`\`
export MVMZ_DEPS_SRC=\$PWD/deps
cd mvmz-ps4
scripts/fetch-deps.sh --jsc      # checks the pins and applies our patches
scripts/build-deps-ps4.sh        # SDL2
scripts/build-ps4.sh --jsc       # libc++, libunwind, ICU, JavaScriptCore, then the app
scripts/make-pkg.sh app          # needs PkgTool and the OpenOrbis piglet sample's modules
\`\`\`
EOF

tar -C "$W" --sort=name --owner=0 --group=0 --numeric-owner --mtime="@$(git -C "$HERE" log -1 --format=%ct "$COMMIT")" \
  -cf - "$NAME" | xz -T0 -6 > "$OUT/$NAME.tar.xz"
ls -la "$OUT/$NAME.tar.xz"
sha256sum "$OUT/$NAME.tar.xz"
# nothing from this machine in it (docs/RELEASE.md)
"$HERE/scripts/release-scan.sh" "$OUT/$NAME.tar.xz"
