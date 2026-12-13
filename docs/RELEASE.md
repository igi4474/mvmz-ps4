# Releases

Checklist for each GitHub release of the PS4 package:

1. Build from the release commit: `scripts/build-ps4.sh` (with `--jsc` once the app runs on
   JavaScriptCore), then `scripts/make-pkg.sh app`.
2. No local paths in the eboot: `strings -a build-ps4/mvmz_app | grep -c "$HOME"` is 0.
3. The pre-push check on the history up to the tag (docs/STATUS.md: no PS4 IP, home paths, user
   names, game or plugin files, Sony modules, 18+ titles, firmware details).
4. **Source, every release:** `scripts/make-source-archive.sh <version>`, then once
   `unshare -rn scripts/make-source-archive.sh --check out/mvmz-ps4-<version>-sources.tar.xz`
   (it must build without network), and attach `mvmz-ps4-<version>-sources.tar.xz` to the
   release next to the pkg. The program is GPL-3.0-or-later; with JSC the package also contains
   LGPL code (JavaScriptCore, WTF) and the archive is its exact source (docs/JSC-STUDY.md §14.1,
   §14.4). The release notes say: "Complete corresponding source of this package: the attached
   mvmz-ps4-<version>-sources.tar.xz (GPL-3.0 §6, LGPL-2.1 §6)."
