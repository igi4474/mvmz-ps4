# STATUS

## HANDOFF (read first)

- **Phase:** 2 (PC core runtime, MV first), go given 2026-12-10 after the Phase 1 gate
  (`docs/PHASE1-GATE.md`). Repo `mvmz-ps4` (private on GitHub once created; GPL-3.0-or-later).
  Not pushed yet: ask before the first push.
- **User decisions at the Phase 1 gate (2026-12-10):** Phase 2 includes the three PS4-only MV
  rendering bugs, the glFinish and bufferSubData fixes, and QuickJS error messages. Alongside,
  capped at ~1 day, three MZ measurements: plain MZ without plugins, -O3/LTO/PGO for QuickJS,
  whether homebrew gets executable memory. Report the numbers; **no JIT work without asking.** If
  plain MZ fits and only heavy plugin sets don't, MZ is supported with a "heavy plugin games may be
  slow" note.
- **Phase 0 results:** `docs/API-INVENTORY.md` (measured), `docs/DESIGN.md`, `docs/NOTES.md`.
- **User decisions (2026-12-09):** GPL-3.0-or-later; reuse from mkxp-z / mkxp-z-ps4 / easyrpg-ps4
  allowed with the origin noted in the commit; `THIRD_PARTY_NOTICES.md` kept current; `Date.now()`
  = monotonic clock anchored to the real time once at startup; all builds use
  `-ffile-prefix-map=$HOME=/build`; the MV <= 1.5 (PIXI 2.x) gap is skipped for now.
- **Phase 2 state (2026-12-10):** done and committed: bufferSubData re-allocation (webgl.c,
  `MVMZ_BUFSUB=plain` off), driver-independent active-uniform table + `name[0]` location retry
  (hypothesis for the MV/Shacc bugs: Shacc lists array/float uniforms differently; MZ's battle hue
  filter also looked unapplied on PS4), present without glFinish + timer-query GPU time + FRAME row,
  `error.stack` header (quickjs patch 0003, `tests/js/error-stack.js`), exec-memory probe
  (`spike/execmem.c`, runs after the summary line), uniform-array GL probe (`glprobe_uniform_arrays`),
  QuickJS build options (`MVMZ_QJS_OPT`, `MVMZ_LTO`, `MVMZ_PGO_GEN/USE`, `scripts/qjs-variants.sh`).
  Plain MZ = `$MVMZ_WORK/games/mz-plain` (hard-linked copy of mz-visu, `plugins.js` empty, two
  VisuStella move-route scripts blanked in Map002 by a scratch script): PC headless map 1.5 ms vs
  8.4 ms with VisuStella. **Next:** PS4 run 3 package (best QuickJS variant), upload mz-plain
  (`/data/mvmz-ps4/games/mz-plain`), user runs it, then report the MZ numbers and the MV/Shacc
  findings; then the Phase 2 runtime proper (DESIGN §3, §5.4-5.9, §6; gate: MV title on PC).
- **Phase 1 (done 2026-12-10):** gate report `docs/PHASE1-GATE.md`. Run 2 logs: klog
  `~/ps4/out/klog/mvmz-spike-run2-20261210.log`, file log + screenshots in
  `~/ps4/out/mvmz-ps4-logs/run2/` (the PS4 `spike-log.txt` appends every run).
- **PS4 run 1 results (2026-12-10):**
  - Launch 1: no GL, eboot lacked the Piglet `--authinfo` (fixed in `scripts/build-ps4.sh`).
  - Piglet: OpenGL ES 2.0, MAX_TEXTURE_SIZE 4096, 16 texture units, depth 16 / stencil 8, no VAO,
    no packed depth/stencil, no blend minmax; highp float in fragment shaders.
  - Octane geometric mean **244** (PC ~2100, ~8.6x slower).
  - Headless JS ms/frame (mean / p99), PS4: mv-yep title 0.72, map 7.8/15.6, menu 1.1, battle
    7.6/32; mz-visu title 4.7, **map 92.5/176**, menu 25/51, battle 65/246. MV fits 60 fps on JS;
    MZ map is ~11x PC and the main problem (VisuStella per-event sprite updates + PIXI 5 bounds,
    see the PC profile).
  - Shader compile+link on Shacc 87-255 ms per program (program binary cache needed).
  - Uploads: 1024x1024 texSubImage2D+finish 16.6 ms (242 MB/s).
  - Draw bench: small glBufferSubData into a buffer still in use stalls ~3.4 ms each (60 batches x
    30 quads: 203 ms/frame; 200 x 10: 684 ms) but 20 x 2000 quads: 1.9 ms submit. Run 2 compares
    subdata / bufferData / ring / offsets to pick the binding's strategy.
  - Rendered pass died at once in both games: Shacc rejects `sample` as an identifier (PIXI 4/5,
    MZ ColorFilter). Fixed: the binding renames later-GLSL keywords (`k_reserved` in webgl.c) and
    maps uniform/attribute names. Present did glFinish after the blit = 33.3 ms per frame; fixed
    (finish, then blit + swap; `GPU finish` now in COUNTERS).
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

- 2026-12-10 (Phase 1, PS4 run 2): MZ rendered full scenario on PS4 (screens match PC), MV
  rendered title then hit PIXI 4/Shacc bugs; present/bufferSubData stalls measured; Phase 1 gate
  report `docs/PHASE1-GATE.md`. Stopped for the go.

- 2026-12-10 (Phase 1, PS4 run 1): authinfo fix, Piglet/Octane/headless numbers above, shader
  `sample` rename, present order fix, buffer-strategy benchmark. Package for run 2 built.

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
