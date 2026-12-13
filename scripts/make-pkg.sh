#!/usr/bin/env bash
# Packs a PS4 package from build-ps4 (scripts/build-ps4.sh). Adapted from mkxp-z-ps4's
# scripts/make-pkg.sh: same PkgTool flow; sce_module/libc.prx, libSceFios2.prx and
# sce_sys/about/right.sprx come from the OpenOrbis piglet sample at package time (never in git).
# usage: scripts/make-pkg.sh app|app-jsc|spike|jsc [output dir]   (default: ~/ps4/out/pkg)
#   app:   the runtime (src/platform/ps4/launcher.c), the release package. Built with
#          scripts/build-ps4.sh --jsc it has both engines (src/js/engine.h: JavaScriptCore when its
#          JIT can run, QuickJS otherwise); without --jsc, or with MVMZ_PKG_ENGINES=quickjs, QuickJS
#          only.
#   app-jsc: the app with both engines under its own title (MVMZ00002), to install next to app.
#   spike: the Phase 1 measurement app. Also packs the Octane benchmark (BSD-3-Clause, fetched
#          outside the repo, MVMZ_OCTANE) and the headless harness (spike/headless).
#   jsc:   the JSC trial (spike/jsc/jsc_trial.c, docs/JSC-STUDY.md §11): mz-bench headless on
#          QuickJS and JavaScriptCore. Needs build-ps4 configured with MVMZ_JSC_DIR.
set -euo pipefail
HERE="$(cd "$(dirname "$0")/.." && pwd)"
OO="${OPENORBIS:-/opt/pacbrew/ps4/openorbis}"
PKGTOOL="${PKGTOOL:-$HOME/ps4/tools/pkgtool/PkgTool.Core}"
SAMPLE="${OO_SAMPLE:-$HOME/ps4/src/oo/samples/piglet}"
FLAVOR="${1:-app}"
PKGOUT="${2:-$HOME/ps4/out/pkg}"
B="$HERE/build-ps4"
export DOTNET_SYSTEM_GLOBALIZATION_INVARIANT=1

case "$FLAVOR" in
  app)
    TITLE="mvmz-ps4"; TITLE_ID="MVMZ00001"; CONTENT_ID="IV0001-${TITLE_ID}_00-MVMZPS4000000000"
    if [ -f "$B/spike/mvmz_app_jsc" ] && [ "${MVMZ_PKG_ENGINES:-both}" != quickjs ]; then
      EBOOT="$B/jsc-app/eboot.bin"; ELF="$B/spike/mvmz_app_jsc"; echo "make-pkg: app with both engines"
    else
      EBOOT="$B/eboot.bin"; ELF="$B/mvmz_app"; echo "make-pkg: app with QuickJS only"
    fi ;;
  app-jsc)
    # the app with both engines under its own title, installed next to the release one
    TITLE="mvmz-ps4 JSC"; TITLE_ID="MVMZ00002"; CONTENT_ID="IV0001-${TITLE_ID}_00-MVMZPS4JSC000000"
    EBOOT="$B/jsc-app/eboot.bin"; ELF="$B/spike/mvmz_app_jsc" ;;
  spike)
    TITLE="mvmz-ps4 spike"; TITLE_ID="MVMZ00090"; CONTENT_ID="IV0001-${TITLE_ID}_00-MVMZSPIKE0000000"
    EBOOT="$B/spike/eboot.bin"; ELF="$B/spike/spike_app" ;;
  jsc)
    TITLE="mvmz-ps4 JSC trial"; TITLE_ID="MVMZ00091"; CONTENT_ID="IV0001-${TITLE_ID}_00-MVMZJSCTRIAL0000"
    EBOOT="$B/spike/jsc/eboot.bin"; ELF="$B/spike/jsc_trial" ;;
  *) echo "unknown flavor $FLAVOR"; exit 1 ;;
esac
# VERSION (e.g. 0.1.0-alpha) -> the SFO's XX.YY: major, then minor and patch (0.1.0 -> 00.10)
APP_VERSION=$(head -n1 "$HERE/VERSION")
if [[ "$APP_VERSION" =~ ^([0-9]{1,2})\.([0-9])\.([0-9])([-+].*)?$ ]]; then
  VERSION=$(printf "%02d.%d%d" "${BASH_REMATCH[1]}" "${BASH_REMATCH[2]}" "${BASH_REMATCH[3]}")
else
  echo "make-pkg: VERSION '$APP_VERSION' does not map to the SFO's XX.YY (major up to 99, minor and patch 0-9)"; exit 1
fi
echo "make-pkg: version $APP_VERSION (SFO $VERSION)"
OUT="$HOME/ps4/out/mvmz-$FLAVOR"

# eboot.bin is made by scripts/build-ps4.sh, not by ninja: refuse a stale one (run 4 went out with
# the previous executable because only ninja had been run)
if [ ! -f "$EBOOT" ] || [ "$ELF" -nt "$EBOOT" ]; then
  echo "eboot.bin is missing or older than $(basename "$ELF"): run scripts/build-ps4.sh first" >&2
  exit 1
fi
rm -rf "$OUT" && mkdir -p "$OUT/sce_sys/about" "$OUT/sce_module"
cp "$EBOOT" "$OUT/eboot.bin"
if [ "$FLAVOR" = spike ]; then
  OCT="${MVMZ_OCTANE:-$HOME/ps4/mvmz-research/bench/octane}"
  mkdir -p "$OUT/spike/octane"
  cp "$OCT"/{base,richards,deltablue,crypto,raytrace,earley-boyer,regexp,splay,navier-stokes,box2d}.js "$OCT/LICENSE" "$OUT/spike/octane/"
  cp -r "$HERE/spike/headless" "$OUT/spike/headless"
fi
if [ "$FLAVOR" = jsc ]; then
  # JSC trial (docs/JSC-STUDY.md §11): the bench and the headless harness
  mkdir -p "$OUT/jsc"
  cp -r "$HERE/spike/headless" "$OUT/jsc/headless"
  cp "$HERE/tools/bench/mz-bench.js" "$OUT/jsc/"
fi
if [ "$FLAVOR" = app ] || [ "$FLAVOR" = app-jsc ]; then
  # UI fonts: Inter (OFL, in the repo) and the CJK fallback for game titles (WenQuanYi Micro Hei,
  # Apache-2.0 / GPLv3; from the mkxp-z checkout, MVMZ_CJK_FONT), as mkxp-z-ps4 ships it
  mkdir -p "$OUT/fonts"
  cp "$HERE"/assets/fonts/*.ttf "$HERE/assets/fonts/LICENSE-Inter.txt" "$OUT/fonts/"
  CJK="${MVMZ_CJK_FONT:-$HOME/ps4/src/mkxp-z/assets/wqymicrohei.ttf}"
  if [ -f "$CJK" ]; then cp "$CJK" "$OUT/fonts/wqymicrohei.ttf"; else echo "note: no CJK font ($CJK): CJK titles show as boxes"; fi
  # optional logo for the boot splash and the picker watermark (text only without it)
  if [ -f "$HERE/assets/logo.png" ]; then cp "$HERE/assets/logo.png" "$OUT/logo.png"; fi
fi
cp "$SAMPLE/sce_module/libc.prx" "$SAMPLE/sce_module/libSceFios2.prx" "$OUT/sce_module/"
cp "$SAMPLE/sce_sys/about/right.sprx" "$OUT/sce_sys/about/"
if [ "$FLAVOR" != app ] && [ "$FLAVOR" != app-jsc ]; then python3 "$HERE/tools/gen/make-icon.py" "$OUT/sce_sys/icon0.png" spike; else python3 "$HERE/tools/gen/make-icon.py" "$OUT/sce_sys/icon0.png"; fi

sfo="$OUT/sce_sys/param.sfo"
"$PKGTOOL" sfo_new "$sfo"
set_sfo() { "$PKGTOOL" sfo_setentry "$sfo" "$1" --type "$2" --maxsize "$3" --value "$4"; }
set_sfo APP_TYPE Integer 4 1
set_sfo APP_VER Utf8 8 "$VERSION"
set_sfo ATTRIBUTE Integer 4 0
set_sfo CATEGORY Utf8 4 gde
set_sfo CONTENT_ID Utf8 48 "$CONTENT_ID"
set_sfo DOWNLOAD_DATA_SIZE Integer 4 0
set_sfo FORMAT Utf8 4 obs
set_sfo SYSTEM_VER Integer 4 1020
set_sfo TITLE Utf8 128 "$TITLE"
set_sfo TITLE_ID Utf8 12 "$TITLE_ID"
set_sfo VERSION Utf8 8 "$VERSION"

(cd "$OUT" && "$OO/bin/create-gp4" -out app.gp4 --content-id "$CONTENT_ID" --path . > /dev/null)
mkdir -p "$PKGOUT"
(cd "$OUT" && "$PKGTOOL" pkg_build app.gp4 "$PKGOUT" > /dev/null)
ls -la "$PKGOUT/$CONTENT_ID.pkg"
