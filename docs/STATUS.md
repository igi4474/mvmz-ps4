# STATUS

## HANDOFF (read first)

- **Phase:** 1 (feasibility spike), started 2026-12-09 after the user's go. Repo `mvmz-ps4`
  (private on GitHub once created; GPL-3.0-or-later). Not pushed yet: ask before the first push.
- **Phase 0 results:** `docs/API-INVENTORY.md` (measured), `docs/DESIGN.md`, `docs/NOTES.md`.
- **User decisions (2026-12-09):** GPL-3.0-or-later; reuse from mkxp-z / mkxp-z-ps4 / easyrpg-ps4
  allowed with the origin noted in the commit; `THIRD_PARTY_NOTICES.md` kept current; `Date.now()`
  = monotonic clock anchored to the real time once at startup; all builds use
  `-ffile-prefix-map=$HOME=/build`; the MV <= 1.5 (PIXI 2.x) gap is skipped for now.
- **Phase 1 state (2026-12-10):** PC side done, including the WebGL binding. `spike_app` runs
  everything in one go: GL probe (info, upload/draw benchmarks), Octane, each game headless with
  null WebGL (every shader program also compiled by the real GL), then **each game again rendered
  through the native WebGL binding** (`src/webgl`, frames on screen, per-phase `GPU` line = present
  + glFinish, `in GL` ms per frame in the COUNTERS line, screenshot per phase into
  `/data/mvmz-ps4/shots`). PS4 package rebuilt 2026-12-10 (`scripts/build-deps-ps4.sh`,
  `scripts/build-ps4.sh`, `scripts/make-pkg.sh spike <dir>`, title ID MVMZ00090, copied to the
  Desktop `ps4-builds`); **first PS4 run still pending**. Upload only `mv-yep` and `mz-visu` to
  `/data/mvmz-ps4/games/<codename>` (`tools/ps4-ftp-upload.py`): the two Escaped Chasm games need
  NW.js `require('fs')` (Bitmap Fonts plugin), which the spike harness lacks, so they fail at boot.
  The Piglet/Shacc modules come from `/data/mvmz-ps4/modules`, else `/data/mkxp-z/modules`. Log:
  klog + `/data/mvmz-ps4/spike-log.txt`. After the PS4 run: write the Phase 1 gate report (≥30 fps
  realistic? DESIGN §7.1 options otherwise) and stop for the user's go.
- **WebGL binding (2026-12-10):** all WebGL 1 methods except `compressedTexSubImage2D`; default
  framebuffer = FBO of the canvas size (packed depth/stencil if the GL has it, else stencil only),
  presented scaled to the screen with the GL state restored. Extensions advertised only when the
  GL has them (`MVMZ_NO_VAO=1` hides VAOs). Element sources read through `__rgba/__w/__h/__premul`
  (see the top of `src/webgl/webgl.c`). PC check: `build-pc/spike/headless_gl <game> spike/headless
  <shot dir>`: MV title/map/battlers and MZ title/battlers render correctly; canvas-backed bitmaps
  (windows, text, menu background, empty battlebacks) are blank until Canvas 2D (Phase 3).
  **Mesa llvmpipe quirk:** MZ's tilemap samples its mipmapped atlas inside an if/else chain and gets
  a too-high LOD there, so ground tiles (atlas 0) come out black on PC; a -1 LOD bias fixes it, so it
  is the driver (derivatives in non-uniform control flow), not the binding. Check on PS4 screenshots.
  On PC most of the rendered frame time is llvmpipe itself (MZ map: 10.5 of 20 ms inside GL calls;
  binding overhead ~1 ms), so PC rendered numbers say nothing about the PS4.
- **PC baseline (WSL2, QuickJS-ng 0.18.0 -O2):** Octane geometric mean ~2100 (9 benchmarks).
  Headless, JS ms per frame (mean / p99):

  | game | title | map | menu | battle | menu open (1 frame) |
  |---|---|---|---|---|---|
  | mv-yep (MV + 38 Yanfly) | 0.08 / 0.13 | 0.99 / 3.4 | 0.13 / 0.25 | 0.90 / 3.5 | ~25 |
  | mz-visu (MZ + VisuStella) | 0.53 / 0.75 | 8.4 / 16.6 | 2.6 / 5.2 | 6.0 / 21 | ~175 |

  The MZ map cost is VisuStella's per-event sprite updates plus PIXI 5's bounds calculation for the
  filtered spriteset (profile: `MVMZ_PROFILE=1`).
- **Outside the repo (never commit):** `$MVMZ_WORK` (default `../mvmz-research`): `games/` (test
  games, built test project), `out/` (traces with screenshots, saves, shaders; `run-all.sh`,
  `labels.json`).
- **Environment:** `. tools/tracer/env.sh` (Node 26 + Chromium libs, no sudo). Full trace set:
  `$MVMZ_WORK/out/run-all.sh` (~25 min), then
  `node tools/tracer/report.mjs --games $MVMZ_WORK/out/labels.json`.

## Test games (local, `$MVMZ_WORK/games/`)

| codename | game | engine | notes |
|---|---|---|---|
| mv-chasm | Escaped Chasm (free, itch.io) | MV 1.6.1, PIXI 4.5.4 | encrypted images+audio; NW.js-only plugin (Bitmap Fonts); no battles |
| mv-chasm2 | Escaped Chasm 2 (in Escaped Chasm's Extras) | MV 1.6.1 | encrypted audio; one map |
| mz-visu | VisuStella MZ Sample Game Project (free, itch.io) | MZ 1.9.0, PIXI 5.3.12 | 10 VisuStella plugins, Effekseer, battles |
| mv-yep | local test project: MV 1.6.1 engine (Escaped Chasm 2) + mz-visu data/art + 38 Yanfly free plugins | MV 1.6.1 | assembled locally, outside the repo; KELYEP_DragonBones off (needs an external library) |

Missing from the set: an MV ≤ 1.5 game (PIXI 2.x); skipped for now (user, 2026-12-09).

## Log

- 2026-12-10 (Phase 1): native WebGL 1 binding (`src/webgl`), stb_image/stb_image_write added
  (`third_party/stb`), headless render mode + `headless_gl` tool, spike_app rendered pass, PS4
  package rebuilt. Findings: MV/MZ run their full scenario on the binding; llvmpipe mip-LOD quirk
  in MZ's tilemap (PC only); Escaped Chasm games cannot run in the spike harness (no `require`).

- 2026-12-09 (Phase 1): CMake build (PC + PS4), QuickJS-ng submodule + patches (Date.now hook,
  legacy RegExp statics), host layer, Octane runner, headless MV/MZ harness, profiler, GL context
  (EGL on PC, SDL2+Piglet on PS4), GL probe, PS4 entry point + compat layer (from mkxp-z-ps4),
  own SDL2 build with the prefix map, packaging. Findings: RegExp.$1 missing in QuickJS (fixed),
  IndexedDB requirement of MZ (placeholder object), fonts.ready value, WSL2 CLOCK_MONOTONIC ~10%
  fast.

- 2026-12-09: tracer built and self-tested; games approved and copied; fixed tracer/bot issues
  found by real games (CSS named properties hidden by the miss-proxy, MZ scene timing, pending
  choices, missing animation files, MV/MZ caught errors invisible, WSL clock steps freezing MV);
  WebGL2 disabled in traces (PS4 = WebGL1); inventory + design written.
