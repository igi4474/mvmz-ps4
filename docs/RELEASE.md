# Releases

Checklist for each GitHub release of the PS4 package:

1. Build from the release commit: `scripts/build-ps4.sh --jsc` (it also builds libc++, libunwind
   and ICU from the pinned sources), then `scripts/make-pkg.sh app`: the app with both engines
   (JavaScriptCore where the JIT works, QuickJS otherwise; docs/JSC-STUDY.md §14.8). It must say
   "make-pkg: app with both engines".
2. **Release scan, must pass (exit 0):**
   `scripts/release-scan.sh ~/ps4/out/pkg/<the release pkg(s)> build-ps4/eboot.bin out/mvmz-ps4-<version>-sources.tar.xz`
   It extracts each pkg with PkgTool (its content is encrypted, so `strings` on the .pkg sees only
   the header) and runs `strings` + `grep` over every file in it, over the eboots, and over the
   unpacked source archive. Patterns: this machine's `$HOME`, user name, host name and git
   e-mail, plus the local pattern file `~/.config/mvmz-ps4/release-scan-patterns` (the pre-push
   check's names, e-mail fragment and console address; kept outside the repository, one extended
   regex per line). Binaries also fail on any `/home/<name>/` or `/Users/<name>/` path and any
   private IPv4 address; our own sources in the archive on any `192.168.` address or home path
   other than the generic examples (`/home/user`). The third-party trees in the archive are the
   upstream files at their pins and are checked for the machine patterns only. Any match: no
   release; fix the cause (e.g. a library built without `-ffile-prefix-map`) and rebuild.
   `make-source-archive.sh` runs the scan on the archive it writes.
3. The pre-push check on the history up to the tag (docs/STATUS.md: no PS4 IP, home paths, user
   names, game or plugin files, Sony modules, 18+ titles, firmware details).
4. **Source, every release:** `scripts/make-source-archive.sh <version>`, then once
   `unshare -rn scripts/make-source-archive.sh --check out/mvmz-ps4-<version>-sources.tar.xz`
   (it must build without network), and attach `mvmz-ps4-<version>-sources.tar.xz` to the
   release next to the pkg. The program is GPL-3.0-or-later; with JSC the package also contains
   LGPL code (JavaScriptCore, WTF) and the archive is its exact source (docs/JSC-STUDY.md §14.1,
   §14.4). The release notes say: "Complete corresponding source of this package: the attached
   mvmz-ps4-<version>-sources.tar.xz (GPL-3.0 §6, LGPL-2.1 §6)."
