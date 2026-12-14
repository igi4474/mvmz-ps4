#!/usr/bin/env bash
# Release check: nothing that identifies the build machine or its network may ship. Scans built
# binaries (eboot.bin, ELF files, folders of them), PS4 packages (extracted with PkgTool: the PFS
# inside a pkg is encrypted, so strings on the .pkg itself sees only its header) and source
# archives (scripts/make-source-archive.sh). Exits 1 and lists every match if anything is found.
#
# usage: scripts/release-scan.sh <file.pkg | file.tar.xz | binary | folder>...
#
# Patterns:
#   identity (everywhere): this machine's $HOME, user name and host name, the git e-mail unless it is
#     a noreply address, and the lines of a local pattern file kept outside the repository
#     (MVMZ_SCAN_PATTERNS, default ~/.config/mvmz-ps4/release-scan-patterns: one extended regex per
#     line, e.g. names, e-mail fragments, the console's address; the same list as the pre-push check)
#   binaries, strict: any /home/<name>/ or /Users/<name>/ path (but the runtime's own Windows layout,
#     /Users/player/ and /Users/Public/) and any private IPv4 address (10/8, 172.16/12, 192.168/16)
#   our sources in an archive: identity, any 192.168. address, any /home/<name> but the generic
#     examples /home/user and /home/u. The third-party trees in the archive are the upstream files at
#     their pinned commits (example paths and version numbers in them are not ours): identity only.
#
# SPDX-License-Identifier: GPL-3.0-or-later
set -euo pipefail
HERE="$(cd "$(dirname "$0")/.." && pwd)"
PKGTOOL="${PKGTOOL:-$HOME/ps4/tools/pkgtool/PkgTool.Core}"
PATFILE="${MVMZ_SCAN_PATTERNS:-$HOME/.config/mvmz-ps4/release-scan-patterns}"
[ $# -gt 0 ] || { sed -n '2,8p' "$0" >&2; exit 2; }

# ---- identity patterns
esc() { printf '%s' "$1" | sed 's/[][\.*^$+?(){}|/]/\\&/g'; }
ID=("$(esc "$HOME")")
U="$(id -un)"; [ ${#U} -ge 3 ] && ID+=("$(esc "$U")")
H="$(hostname 2>/dev/null || true)"
if [ ${#H} -ge 3 ] && [ "$H" != localhost ]; then
  ID+=("$(esc "$H")")
  [ "${H,,}" != "$H" ] && ID+=("$(esc "${H,,}")")   # also lower case
fi
E="$(git -C "$HERE" config user.email 2>/dev/null || true)"
[ -n "$E" ] && [[ "$E" != *noreply* ]] && ID+=("$(esc "$E")")
if [ -f "$PATFILE" ]; then
  while IFS= read -r l; do [ -n "$l" ] && [ "${l:0:1}" != "#" ] && ID+=("$l"); done < "$PATFILE"
else
  echo "release-scan: warning: no local pattern file $PATFILE (names, e-mail, console address)" >&2
fi
IDPAT="$(IFS='|'; echo "${ID[*]}")"
IP='(^|[^0-9.])(10|192\.168|172\.(1[6-9]|2[0-9]|3[01]))\.[0-9]{1,3}\.[0-9]{1,3}([^0-9.]|$)'
STRICT="$IDPAT|/home/[^/[:space:]]+/|/Users/[^/[:space:]]+/|$IP"
OURS="$IDPAT|192\.168\.[0-9]|/home/[A-Za-z0-9._-]+"

TMP="$(mktemp -d "${TMPDIR:-/tmp}/mvmz-release-scan.XXXXXX")"
trap 'rm -rf "$TMP"' EXIT
FOUND=0
report() {   # report <file> <match lines>
  [ -n "$2" ] || return 0
  FOUND=$((FOUND + 1))
  echo "MATCH in $1:"; printf '%s\n' "$2" | head -10 | sed 's/^/    /'
}

# strings of a binary (or any file) against the strict patterns
scan_binary() {
  local m
  m="$(strings -a -n 6 "$1" | command grep -aE "$STRICT" | command grep -avE '/Users/(player|Public)/' || true)"
  report "$1" "$m"
}

scan_tree_binaries() { while IFS= read -r -d '' f; do scan_binary "$f"; done < <(find "$1" -type f -print0); }

scan_pkg() {
  local d="$TMP/pkg-$(basename "$1")"
  scan_binary "$1"   # the plaintext header (param.sfo entries)
  DOTNET_SYSTEM_GLOBALIZATION_INVARIANT=1 "$PKGTOOL" pkg_extract "$1" "$d" > /dev/null \
    || { echo "release-scan: cannot extract $1 with PkgTool" >&2; exit 2; }
  [ -n "$(find "$d" -type f -name eboot.bin)" ] || { echo "release-scan: no eboot.bin in $1" >&2; exit 2; }
  scan_tree_binaries "$d"
}

scan_archive() {
  local d="$TMP/src-$(basename "$1")" top m
  mkdir -p "$d"
  tar -xJf "$1" -C "$d" --no-same-owner
  top="$(find "$d" -mindepth 1 -maxdepth 1 -type d | head -1)"
  # identity: every file, text or binary
  m="$(command grep -raEl "$IDPAT" "$d" || true)"
  [ -z "$m" ] || report "$1 (identity)" "$(printf '%s\n' "$m" | sed "s|$d/||")"
  # our files: the repository and the generated SOURCES.md
  m="$(command grep -rnIE "$OURS" "$top/mvmz-ps4" "$top/SOURCES.md" 2>/dev/null \
       | command grep -vE '/home/(user|u)([^A-Za-z0-9._-]|$)' | sed "s|$d/||" || true)"
  report "$1 (our sources)" "$m"
  # binaries we put into the archive ourselves (none expected outside deps/)
  while IFS= read -r -d '' f; do
    command grep -qI . "$f" || scan_binary "$f"
  done < <(find "$top/mvmz-ps4" -type f -size +0 -print0)
}

for a in "$@"; do
  if [ -d "$a" ]; then scan_tree_binaries "$a"
  elif [[ "$a" == *.pkg ]]; then scan_pkg "$a"
  elif [[ "$a" == *.tar.xz ]]; then scan_archive "$a"
  elif [ -f "$a" ]; then scan_binary "$a"
  else echo "release-scan: no such file: $a" >&2; exit 2
  fi
done
if [ "$FOUND" -gt 0 ]; then
  echo "release-scan: FAILED, $FOUND file(s) with matches: do not release" >&2
  exit 1
fi
echo "release-scan: clean ($# input(s))"
