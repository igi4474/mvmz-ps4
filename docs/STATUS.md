# STATUS

## Later (agreed with the user; not before the first alpha unless asked)

- **Video playback** (2026-12-14). Today a `<video>` reports loaded, then ended, so "Play Movie"
  cutscenes are skipped silently (DESIGN 5.11). Seen in mv-chasm: 8 movies, VP8 816x624 24 fps +
  Opus 48 kHz stereo, 19-62 s. Plan, about 3-5 days:
  - WebM demuxing with nestegg (ISC), VP8/VP9 with libvpx (BSD, x86 SIMD built), Opus with
    libopus (BSD), Vorbis with our libvorbis. Pinned in fetch-deps; prefix map; source archive and
    release scan.
  - Decoding on a background thread a few frames ahead. Audio as a mixer stream with the video's
    volume; the audio clock picks the frame.
  - In present, the three colour planes as GL textures, converted by a shader, drawn over the game
    at the screen's scaling; rotating texture sets (Piglet upload hazard).
  - Real `<video>` element: src (files and `blob:`), load/play/pause, currentTime, volume, size,
    loadeddata/ended/error. Paused with the in-game menu. canPlayType('video/webm') once it works.
  - Tests: a generated clip (libvpx's encoder) on PC, a compat-scenario step, mv-chasm on the console.
  - Risk: VP9 at 1080p on the Jaguar cores, so measure before promising it.
  - Later still: video as a WebGL texture (plugins); `.mp4`/H.264-only games (system decoder or a
    software one).
- **Isolated 40-65 ms frames during play on JSC** (2026-12-14): the periodic-spike hunt (STATUS
  HANDOFF 2026-12-14).
- **Scene and map change hitches** (black screen while loading): not a priority.

## HANDOFF (read first)

- **Latest:** Ultrareview checkpoint 1 fixed, PS4 app on the runtime built (2026-12-11); next the
  mv-coffin PS4 run 7 done (works, 60 fps mostly, saves and audio good). The newest dated HANDOFF at the end of this
  file is the place to start.
- **Phase:** 2 (PC core runtime, MV first), go given 2026-12-10 after the Phase 1 gate
  (`docs/PHASE1-GATE.md`). Repo `mvmz-ps4` (private on GitHub once created; GPL-3.0-or-later).
  Pushed to GitHub (private) at the end of sessions after the pre-push check, when the user asks.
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
  **Corrected 2026-12-11:** the black MZ tiles on PC were not an llvmpipe LOD quirk but mediump
  precision: Mesa runs mediump at 16 bits, too coarse for a 2048 atlas. The binding now runs
  mediump/lowp at highp when the GPU has 32-bit highp (as desktop Chrome does), see Log.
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
| mv-coffin | commercial 18+ MV game (user's own copy; codename only) | MV 1.6.x, PIXI 4.5.4 | own asset encryption, packed loader (Buffer + zlib + sha256), saves/config/logs under %APPDATA%. PC: title, intro dialogue, map, autosave and save work. Its streaming audio plugin (stbvorbis_stream) needs WebAssembly or a Worker: substitute it with native Ogg in Phase 3. Dialogue-heavy: PS4 run after Phase 3 text |
| mv-yep | local test project: MV 1.6.1 engine (Escaped Chasm 2) + mz-visu data/art + 38 Yanfly free plugins | MV 1.6.1 | assembled locally, outside the repo; KELYEP_DragonBones off (needs an external library) |

Missing from the set: an MV ≤ 1.5 game (PIXI 2.x); skipped for now (user, 2026-12-09).

## Log

- 2026-12-11 (Phase 3): Canvas 2D on pixman + FreeType; Web Audio on a native mixer with
  libvorbis and the stbvorbis substitute; QuickJS API fix (JS_NewTypedArray read argv[1..2]
  past argc); WebGL mediump -> highp (mz-visu map black on PC, tile seams); Canvas 2D
  differential test vs Chromium with fixes for textBaseline top/middle/bottom, arc/bezier
  flattening and missing spaces. Details in the HANDOFF at the end.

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

### HANDOFF addendum 2026-12-10 (evening) — user's run-4 additions, state when the session stopped
Done (commits ccb8bd5 and the one after it):
- PS4 IP scrubbed from the whole history (filter-branch; HEAD tree identical; no object holds it).
- Bellard QuickJS 2026-06-04 variant (`-DMVMZ_JS_ENGINE=bellard -DMVMZ_BELLARD_SRC=~/ps4/mvmz-research/src/dl-quickjs-2026-06-04/quickjs-2026-06-04`).
  PC -O2: Octane 2351 vs 2082 ng (+13%); map ms mv-yep 0.94/1.01, mz-visu 7.73/8.65, mz-plain 1.43/1.54
  (results ~/ps4/mvmz-research/out/qjs-bellard-20261210). All 3 scenarios complete. Gaps: no
  Error.captureStackTrace (no game here uses it); stack header is built at construction (4 of 13
  error-stack checks differ: name set after construction). build-ps4 is NOW configured as Bellard -O2
  (no LTO/PGO) and builds; run 4 headless numbers compare with run 2 (ng -O2).
- Catch-up: harness = virtual clock, measured 1.00 updates/frame (SPLIT rows). PC mz-visu map: one
  update 7.0 ms, render 1.8 ms. Real hardware: MZ runs round(smoothed dt) updates, max 2, so frames
  slower than ~25 ms cost 2 updates + render.
- Plugin profile (spike/sampler.c, MVMZ_SAMPLE=0.25, build with -DMVMZ_QJS_PROFILE=ON): mz-visu map,
  EventsMoveCore 49% self / 68% incl, MessageCore 24% incl; obfuscator string decoders ~28%.
- Targeted-patch experiment: resolving obfuscator.io decoder calls to literals (scratch tool
  deob-strings.js, copy games/mz-visu-deob, NOT uploaded) -> PC map 8.89 -> 4.61 ms, update 7.03 ->
  2.97, battle 6.26 -> 3.47; same scenario result. NEEDS USER DECISION (plugin terms of use) before
  becoming a runtime feature. After it, EventsMoveCore is 28% self / 54% incl, spread over per-event
  work (Game_Event.update override 4%, isSpriteVS8dir, getEventIconData, shadows, labels).
Then done (commit 3e7ed94): canvas buffer ring (3 colour buffers; MVMZ_CANVAS_BUFFERS=1 = old),
GPU timer query without the swap, diagnostic passes (MV with MVMZ_BUFSUB=plain, first MZ game's
boot with MVMZ_GL_DEBUG=1, screenshots tagged). Checked on PC (Mesa): MV/MZ scenarios complete,
screenshots right. MZ menus/windows are black on PC and PS4 alike: the spike's Canvas 2D is a stub
(Phase 3), not a binding bug.
Run 4 package: ps4-builds 19:35 (MVMZ00090, Bellard QuickJS -O2, no LTO/PGO). Games on the PS4:
mv-yep, mz-visu, mz-plain (mz-visu-deob not uploaded: waits for the user's decision). Read in run 4:
FRAME rows (30 fps cap gone?), COUNTERS GPU ms, SPLIT rows, Octane/headless vs run 2 (ng -O2),
the two diagnostic passes and their tagged screenshots.
Next after run 4: PHASE1-GATE/NOTES update, engine decision (ng vs Bellard), then Phase 2 runtime.

### HANDOFF 2026-12-10 ~21:00 — run 4 read, user decisions applied, run 5 packaged
User decisions (evening): Bellard QuickJS default (done, vendored third_party/quickjs-bellard, ng via
-DMVMZ_JS_ENGINE=ng); string resolver as runtime feature with strict rules (done: src/js/strres.c,
tests/c/strres_test.c, README section; per-game menu toggle = MVMZ_STRRES=0 until the menu exists);
FPS note corrected (DESIGN 5.12); real-play estimate written (PHASE1-GATE run 4 section: mz-visu
maps ~40% game speed now, ~50% once the vsync stall is fixed; battle 40-67%). JIT parked until after
the MV/MZ release. Then: Phase 2, MV first.
Run 4 read (PHASE1-GATE): buffer ring did not remove the 2-vsync frame; bufsub-plain MV renders fine
(re-allocation is not what fixed run 2's MV bugs); GL-debug pass did not catch the boot errors.
Run 5 package (ps4-builds 20:49): same games as run 4 (mz-visu is now resolved in memory, so it
should match mz-visu-deob); diagnostic passes: MZ and MV with MVMZ_GL_TRACE=4 (logs every binding
call over 4 ms and every GL error with its call), MV with swap interval 0 (screenshots tagged
gltrace / novsync). Not started by the user yet.

### HANDOFF 2026-12-10 ~21:20 — Phase 2 runtime on PC; run 6 packaged
Phase 2 (MV first) built: `build-pc/mvmz [--virtual-clock] [--test lib.js --test x.js] [--shots DIR]
[--storage FILE] [--frames N] <game>`. Native loop/files/fs/text/image + JS prelude (DESIGN 3.4).
MV (mv-yep) and MZ (mz-plain, mz-visu with the resolver) boot, reach title and map by keyboard,
open the menu, save and load through NW.js fs (MZ save format checked against NW.js's: pako zip
as a UTF-8 string). Escaped Chasm reaches its intro map (needs Canvas 2D text to go further).
API tests: tests/api (events-timers, net, dom, nwjs; 41 checks) in ctest. Gate "MV title screen
on PC" met (2D canvas stubbed as allowed). Next: Phase 3 (Canvas 2D on pixman/FreeType, fonts,
Web Audio, differential tests), then Ultrareview checkpoint 1.
Run 5 read (PHASE1-GATE): WebGL flush() waited 12 ms per frame on Piglet -> no-op now. Run 6
package (ps4-builds 21:18): same spike + one pass with MVMZ_GL_FLUSH=1 for comparison; expect
16.7 ms frames on MV's title. Not started by the user yet. The spike still uses its own JS
harness (spike/headless); the new runtime has no PS4 entry point yet (Phase 4).

### 2026-12-10 ~22:30 — GitHub backup, new test game mv-coffin
- Private repo igi4474/mvmz-ps4 created, main pushed (history checked first: no PS4 IP, home
  paths, user names, game/plugin files, Sony modules or 18+ titles).
- mv-coffin (copy of www/ + package.json in $MVMZ_WORK/games/mv-coffin): needed Node `zlib`,
  `crypto` (sha256), a Windows profile with drive paths (its save code), a callable
  EventEmitter, and a greenworks answer. All added generically (DESIGN 5.8), tests in
  tests/api/nwjs.js.
- mv-coffin: commercial 18+ MV game (user's own copy; codename only). The runtime has no DRM bypass of its own. On PC
  the copy reaches title, intro (12 messages), map 3 and saves into %APPDATA%. Next for it: native
  substitute for stbvorbis_stream.js (Phase 3, with Web Audio).
- GitHub: push only when the user asks.

### HANDOFF 2026-12-10 ~23:00
- State: Phase 2 runtime done on PC (MV, MZ, VisuStella, mv-coffin play to map + save/load).
  PS4 run 6: MV 60 fps everywhere (flush no-op), plain MZ 60 fps except battle ~40, mz-visu map
  ~23 fps (JS-bound). ctest 7/7. Latest commits local, not pushed (push only when asked).
- Next: Phase 3. 1) Canvas 2D (text first: messages/menus), fonts. 2) Web Audio + native Ogg,
  incl. a substitute for stbvorbis_stream.js (mv-coffin). 3) Differential tests. Then
  Ultrareview checkpoint 1 (tell the user: /code-review ultra), then a PS4 run with mv-coffin.
- Open: MZ per-frame GL errors 0x0501/0x0502 (outside binding calls; present/blit path?);
  MZ render share 18-31 ms (Phase 6); stb deflate ~2x zlib size (miniz if saves matter).
- klog: capture stopped at wrap-up; start one new nc capture for the next PS4 run.

### HANDOFF 2026-12-11 — Phase 3 done on PC; start here
- State: Phase 3 (Canvas 2D, fonts, Web Audio, differential tests) done and committed on PC; ctest
  9/9 (api_audio 20 tests, api_webgl 2). Commits local, not pushed (push only when asked).
  `tests/scenarios/basic.js` (title -> New Game -> map -> menu -> items) passes on mv-yep, mz-plain,
  mz-visu; mv-coffin reaches its map (its intro event keeps the menu shut, as before).
- Canvas 2D: pixman + FreeType (`src/canvas/`), 16 sub-scanline exact-coverage rasteriser, Skia-like
  fake bold/italic, Blink's em-box baselines. Differential test vs headless Chromium:
  `. tools/tracer/env.sh; node tools/diff/canvas2d.mjs --font <game font> [--font2 <main font>]`
  (67 cases + measureText; report in `$MVMZ_WORK/out/diff-canvas2d/report.html`). All within
  limits with mv-yep's M+ 1m, mz-visu's M+ 1m WOFF and MZ's 2p-subset + 1m pair; measureText equal.
  Known, deliberately not copied: Skia hairlines for strokes <= 1 px, Chromium's AA variants, and
  its smoothed drawImage reading outside the source rectangle.
- Audio: `src/audio/mixer.c` (Web Audio graph, 128-frame blocks, 48 kHz, libvorbis; sounds > 12 s
  stream-decode), `webaudio.js` (AudioContext etc., `<audio>` through the mixer), stbvorbis
  substitute in boot.js (mv-coffin's AudioStreaming.js). PC: `MVMZ_AUDIO_WAV=out.wav` writes the
  mix; checked for all five games (mv-coffin streamed BGM without gaps at chunk joins).
- WebGL: mediump/lowp promoted to highp (fixed mz-visu's black map and MZ tile seams on PC).
  Piglet reported highp float in fragment shaders, so the promotion applies on PS4 too: check MZ
  maps and shader compile times there.
- Next: 1) Ultrareview checkpoint 1 (DESIGN §9: the user runs `/code-review ultra`). 2) PS4 run
  with mv-coffin: the PS4 eboot still runs the spike harness (`mvmz_app_main`); it needs the PS4
  entry on `mvmz_runtime_run` (pads -> Gamepad, a SceAudioOut thread calling
  `mvmz_audio_render`, `mvmz_audio_set_device` so the frame pump stops rendering, save paths).
- Open: MZ per-frame GL errors 0x0501/0x0502; MZ render share (Phase 6); OfflineAudioContext and
  oscillators render silence; video still reports ended at once (DESIGN 5.11).
- klog: no capture running; start one new nc capture for the next PS4 run.

### HANDOFF 2026-12-11 (evening) — review fixed, PS4 app built; start here
- Ultrareview checkpoint 1 (free review 1 of 3; the user keeps the other 2 for before the first
  public release): all 9 findings reproduced by a test first, then fixed (one commit each): glyph
  cache emptied mid-line (use-after-free), saves under a literal `C:` folder and refused when the
  user folder is inside the game folder, never-connected / stopped sources leaking nodes and never
  ending, `document.fonts.add()` faces never loading (now on first use), chained Ogg stereo->mono
  overflow, font instances capped at 1024 (now unlimited ids, 256 live FT sizes, LRU), decoded
  images premultiplied (now straight; Canvas 2D keeps a premultiplied copy), `require('crypto'/
  'zlib')` for code that needs a missing part (now MODULE_NOT_FOUND, as plugins expect), 0px fonts
  (now draw nothing). New tests: `c_font`, `c_audio` (ASan), `api_saves_ps4`, `api_saves_prefix`,
  `api_pads`. ctest 14/14. Game screenshots before/after the fixes pixel-identical (5 games).
- Not fixed, known: FreeType sizes are in 1/64 px (8.01 px draws as 8.015625); a FontFace used
  only through a DOM element's style does not load; chained Ogg with different sample rates per
  link; the require scan cannot see encoded strings (mv-coffin keeps getting crypto, as wanted).
- **User items:** 1) Listening: WAVs of all five games (title, map, battle, SE bursts) with cue
  lists and a guide in `$MVMZ_WORK/out/listen-20261211/LISTEN.md` (scenario
  `tests/scenarios/listen.js`); waiting for the user's ears. Known before listening: clipping in
  mv-yep and mz-plain only during the fast cursor bursts. Listen on the PS4 too in the next run.
  2) Performance counters (user request, accepted): built, see below.
- PS4 app: `src/platform/ps4/launcher.c`, `scripts/build-ps4.sh` -> `build-ps4/eboot.bin`,
  `scripts/make-pkg.sh app` -> `IV0001-MVMZ00001_00-MVMZPS4000000000.pkg` (title "mvmz-ps4").
  Runs the game named in `/data/mvmz-ps4/launch.txt`, else the first folder in
  `/data/mvmz-ps4/games`; user folder `/data/mvmz-ps4/user/<game>`; log `/data/mvmz-ps4/log.txt`
  + klog. DS4 -> Gamepad (standard mapping), SDL audio 48 kHz -> mixer. Not run on the console yet.
- STATS every 5 s (PS4) / `--stats SEC` (PC): frame times, JS, present, texture + buffer upload
  bytes per frame, text ms, image decodes, sound decodes, streamed decoding, audio render per call
  with late count. PC mz-visu at 60 fps: render 0.005 ms mean per 2.67 ms call, late 0.
- **PS4 run 7 (2026-12-11, mv-coffin, first run of the app):** works. Starts in ~0.7 s (game
  scripts 0.5 s), DS4 as gamepad, mostly a steady 60 fps, no visible bugs (user). Saves: the game
  writes autosaves, global and config into its %APPDATA% = `/data/mvmz-ps4/user/mv-coffin/Users/
  player/AppData/Roaming/...`; loading after a restart works (user). Music "sounds great" (user);
  audio render late 0 in the whole run. The game has no battle system. Klog
  `~/ps4/out/klog/mvmz-app-run7-20261211.log`. STATS findings (Phase 6 material, no bugs):
  1) one ~45 s stretch at 30 fps (~4.5-5.5 min in): JS 15.4 ms + present 18 ms per frame, no
     uploads or decodes -> GPU-heavy scene; misses every vsync.
  2) Scene-change hitches: image decodes + big texture uploads (one frame 113 MB, 588 ms); sound
     decodes on the JS thread up to ~130 per 5 s (~0.75 s, longest 8.7 ms) -> candidate for the
     worker pool (DESIGN 5.5).
  3) Audio render up to 3.9 ms per 10.67 ms call in one scene (0.6-1.7 elsewhere; drops at scene
     change, so not a leak): mixer cost per source worth profiling.
- Still open for the user: the PC WAVs in `$MVMZ_WORK/out/listen-20261211/` (PS4 listening done in
  run 7).
- Next: Phase 4 (game picker, runtime menu) or Phase 6 tuning from the run 7 STATS, as the user
  decides; MZ games on the app (mz-visu, mz-plain are on the console) to compare with run 6.
- Open: as before (MZ GL errors 0x0501/0x0502, MZ render share, OfflineAudioContext/oscillators
  silent, video).
- klog: capture of run 7 still running at the end of the session (`pkill -f klog.sh` stops it);
  `~/ps4/tools/klog.sh` starts one.

### HANDOFF 2026-12-11 (night) — Phase 4 on the console; start here
- User's order (2026-12-11): 1) PS4 run of mz-plain + mz-visu on the app (done: run 8). 2) Phase 4
  picker + touchpad menu incl. the FPS limit slider (done, below). Alongside: sound decoding on the
  worker pool (done) and the cursor-burst clipping (done). Leave the GPU-heavy scene and the
  mixer cost for the tuning phase. After Phase 4: plan the first public alpha, Ultrareview 2
  before it (the user starts it). Push after each session.
- Audio: look-ahead limiter on the output (1 ms, -0.3 dBFS, 60 ms release): listen scenario
  clipped samples mv-yep 72 -> 0, mz-plain 82 -> 0, otherwise bit-identical (+48 frames).
  Sound decoding (decodeAudioData, stbvorbis substitute reads) on 2 worker threads
  (`src/host/workers.c`), completions drained once per frame; TSan clean.
- Phase 4 (DESIGN 5.12): picker, in-game menu, settings, generated picker music, error screen,
  FPS limit (swap interval, else timed). `tests/ui/ui_shots.c` in ctest (15/15).
- **PS4 run 8 (2026-12-11):** user: "the app works correctly", "looks really good". First build:
  the touchpad opened nothing. The PacBrew SDL2 PS4 driver reports the touchpad as `start` (raw
  b6) and Options as `back` (raw b4); now read raw (4edf910). Second build: menu Resume, Quit to
  game list (relaunch into the picker, twice) and Quit all logged as expected; audio late 0
  everywhere. Not exercised on the console: FPS limit below 60 (no "FPS limit 30" line).
  Klog `~/ps4/out/klog/mvmz-app-run8-20261211.log`. STATS vs run 6 (tuning phase material):
  - mz-plain: 60 fps (p50 16.7 ms) outside battle; battle 30 fps (JS 21 + present 12 ms > 16.7;
    run 6 ~40, which drew no Canvas 2D yet). Scene loads: JS stalls up to 2.3 s.
  - mz-visu: map ~23-25 fps (JS ~42 ms), as run 6. One earlier scene ran ~60 s at ~10.5 fps:
    JS ~80 ms, ~300 KB buffer uploads per frame, no texture uploads or text: not identified yet
    (ask the user what was on screen, or find it on PC with --stats).
- Next: Phase 4 leftovers (FPS limit 30 check on the console), then plan the public alpha with the
  user; tuning (GPU-heavy mv-coffin scene, mixer cost, mz-visu 10 fps scene, MZ battle 30 fps,
  scene-load JS stalls).
- Console: `launch.txt` renamed to `launch.txt.off` (picker shows); `mz-visu-deob` test folder is
  still in games/.

### HANDOFF 2026-12-12 — engine comparison (step 1) on PC; start here
- User's goal (2026-12-11): a steady 30 fps for heavy MZ games (mz-visu). Step 1 = measurement only:
  JS per update and render in V8 JIT, V8 --jitless, our QuickJS, JSC with/without JIT. No engine port
  or JIT work until the user has seen the numbers. Step 2 (alongside): profiler, GC tuning, image
  decoding on workers, MZ GL errors.
- Done (PC): `tools/bench/` (mz-bench.js, bench-chromium.mjs, run-all.sh, summary.mjs), runtime
  `MVMZ_GL_TIME=1` (time inside WebGL methods), test API `realNow()`/`glTime()`. Results and method
  in NOTES "Engine comparison": QuickJS is 2.1-2.5x slower than V8's JIT and 1.7-3.7x slower than
  JSC's; both engines' interpreters are slower than QuickJS. Results in
  `$MVMZ_WORK/out/bench-20261212/` (summary.txt).
- PS4 bench support (built and packaged, not run): `launch.txt` may carry `test <file.js>`,
  `virtual-clock`, `gl-time` after the game folder. For a console run: copy
  `tools/bench/mz-bench.js` to `/data/mvmz-ps4/mz-bench.js` and write launch.txt as
  `mz-visu` / `test /data/mvmz-ps4/mz-bench.js` / `virtual-clock` / `gl-time`; the `BENCH {...}` line
  lands in log.txt, then the app quits. Package: `~/ps4/out/pkg/IV0001-MVMZ00001_00-MVMZPS4000000000.pkg`.
- Next: review the step 1 numbers with the user; a PS4 bench run (gives the PS4 render JS/GL split
  and the PS4/PC ratio on identical frames); then step 2.
- WebKit: `~/ps4/tools/webkit-libs/` (libraries + MiniBrowser wrapper; Playwright webkit-2388 in
  ~/.cache/ms-playwright).


### HANDOFF 2026-12-12 (evening) — JIT trials done; console run pending; start here
- User's rules for this phase: trials and studies only, no engine port or JIT integration until
  the user has seen the numbers. Goal: steady 30 fps on mz-visu before any release; MV smoothness
  first.
- Done: quickjs-jit trial (no gain, compile stalls; NOTES "JIT trials"), `docs/JSC-STUDY.md`,
  `spike/jitbench.c` (PC numbers in NOTES). Step 2: STATS scene/map + GC lines, GC policy
  "scene" (test option), images decoded on workers, upload log, menu "When behind".
- Console run checklist (PS4 FTP was off all session, nothing uploaded):
  1. Install the new pkg (`scripts/make-pkg.sh app` after `scripts/build-ps4.sh`).
  2. Upload `tools/bench/mz-bench.js` to `/data/mvmz-ps4/mz-bench.js` and launch.txt:
     `mz-visu` / `test /data/mvmz-ps4/mz-bench.js` / `virtual-clock` / `gl-time` / `jit-bench` /
     `swap-probe` / `upload-log 4096`. BENCH, BENCHPHASE and jitbench lines land in log.txt.
  3. Second run: the same with `pgl-buffers 3` (log line "Piglet config 0x5C" shows what took).
  4. A third run with `gc scene`: compare the STATS js gc lines, the heap, and whether map changes
     still stutter (the user saw momentary drops at map changes and GC pauses).
  5. MV: play mv-coffin where it dropped to 30/24 fps; the STATS lines now say where.
  6. Unchecked items: FPS limit 30; fast cursor sounds still clipping after the limiter fix.
  7. Delete `/data/mvmz-ps4/games/mz-visu-deob` (user allowed).
  Remove launch.txt afterwards so the picker comes back.

### HANDOFF 2026-12-12 (night) — console runs 8-13 done; JSC trial approved; start here
- Console results (NOTES "Console runs 8-9" and this list):
  - FPS limit 30 works now (timed; Piglet ignores swap intervals above 1).
  - late-swap (default): a late frame at 60 fps swaps at once; mv-coffin map stretches at 30-45 fps
    went to 55-60; the user saw no tearing. `vsync-strict` turns it off.
  - GC policy "scene" (default): no automatic collection in play; dips to ~50 fps at most.
    `gc auto` turns it off.
  - Cursor sounds: no clipping (STATS: 0 clipped samples, peak 0.47).
  - Triangle works (run 13 pad-log: raw b3 -> y -> menu); run 12's miss did not recur.
  - Scene and map change hitches (black screen) are not a priority for the user. Two fixes stay:
    native lz-string for MV saves, no menu snapshot on map transfers.
- New tools: profiler in the runtime (MVMZ_SAMPLE, MVMZ_SAMPLE_SLOW, build-prof with
  MVMZ_QJS_PROFILE), STATS GC/heap/audio-clip lines, launch.txt options (see launcher.c header).
- Next: JSC trial milestone 1 (docs/JSC-STUDY.md §11): JSC with JIT headless on the console,
  mz-bench map and battle JS against QuickJS; go/no-go criteria a-d; stop at 3 weeks if any fails.

### HANDOFF 2026-12-13 — mimalloc is the PS4's allocator; JSC criteria a-d met; start here
- docs/JSC-STUDY.md §12-§13. JSC trial: (a) JIT works, (b) 2-6x QuickJS, (c) no compile stall over
  100 ms (with mimalloc, defaults), (d) fits: the process may map ~1.68 GB of plain memory, the app
  with JSC is estimated at ~850 MB mapped.
- mimalloc 3.7.2 in every PS4 program, enforced at link time (cmake/check-allocator.sh) and at
  start-up (alloc_check.c). Console facts that shaped the port: zeroed thread-locals in new threads,
  madvise frees nothing (decommit = map over), prioritised constructors never run (OpenOrbis
  link.x), mapping budget ~1.68 GB (arenas of 128 MB).
- launch.txt: `mem-probe`, `mem-limit` (after the last game of a queue), `mi <option> <n>`;
  jsc-trial.txt: `mi_<option>=n`; jsc-trial-next.txt queues the next launch's settings.
- Next: the user's decision on the JSC go/no-go; JSC's non-GC malloc peak (+75 MB) if memory
  matters later.

### HANDOFF 2026-12-13 (evening) — reproducible JSC build, source archive, the app on JSC; start here
- docs/JSC-STUDY.md §14.4. JSC/ICU/libc++ build from a clean checkout (`fetch-deps.sh --jsc`,
  `build-ps4.sh --jsc`); `make-source-archive.sh` + `--check` (built offline from the archive);
  docs/RELEASE.md: attach the archive to every release.
- Every binding, the loop and the runtime host are on the engine layer; QuickJS stays the default
  (ctest 24/24 with JSC configured: 15 QuickJS + 9 API tests on JSC). PC program on JSC:
  `build-pc/spike/mvmz_jsc`; PS4: `scripts/make-pkg.sh app-jsc` (title MVMZ00002), built, not yet
  on the console (FTP was off).
- Run I (JSC trial: slow frames split, GL storage reported vs not, GL error trace) is queued on the
  console (jsc-trial.txt, next, next2); logs jsc-trial-log-I1/I2/I3.txt.
- libunwind 18 from the pinned LLVM (the prebuilt one held local paths); `scripts/release-scan.sh`
  (docs/RELEASE.md step 2) fails a release on any local path, user name or private address in the
  pkgs, eboots or source archive; its private patterns live in ~/.config/mvmz-ps4 (not in git).

### HANDOFF 2026-12-14 — one app with both engines; compatibility pass on PC; start here
- docs/JSC-STUDY.md §14.7 (end) and §14.8. JSC's memory settings are on by default (heap sized
  for 512 MB, 32 MB malloc budget, idle work up to 4 ms before present).
- One package, both engines: `build-ps4.sh --jsc` + `make-pkg.sh app` (MVMZ00001). Start-up JIT
  probe (`jit-probe.running` / `.failed` markers in /data/mvmz-ps4); engine per game or global in
  the in-game menu ("JS engine"), launch.txt `engine` and `then@<engine> <game>`. JSC runs only
  with its JIT; otherwise QuickJS, logged.
- Compatibility pass on PC (`tests/scenarios/compat.js`): mv-coffin, mv-yep, plain MZ and mz-visu
  log the same steps on both engines (start, New Game, map, menu, items, save, battle, audio,
  load); mz-bench checksums equal. One difference, QuickJS's: Array.prototype.sort with an
  inconsistent comparator (YEP_ItemCore), fixed by quickjs patch 0006.
- Release scan clean on the new pkg and both eboots (libunwind from the pinned LLVM since
  2026-12-13).
- **Low priority (user, 2026-12-14):** isolated 40-65 ms frames during play on JSC (no load; run M:
  map ~30 a minute, battle ~60 a minute counting loads). The periodic-spike hunt is dropped for
  now; the frames under 10 fps are map loads, which do not matter (black-screen hitches).
- Next: the console compatibility run (launch.txt queue, 4 games x 2 engines), then the
  first public alpha list.

### HANDOFF 2026-12-14 (afternoon) — review fixed; console compatibility and bench run done; start here
- Fresh review (16 findings): all fixed, each with a test where one can run on the PC (commits
  "review finding N"). Finding 9's stricter build checks showed the PS4 engine-overlap check had
  never compared anything (its object list arrived as one argument); fixed.
- Console run (pkg 00.10 from before the review fixes; 11 starts, JIT check and allocator check
  passed at each, no errors in the log): mv-coffin compat passed on QuickJS and got stuck at
  "loaded" on JSC (twice). Not JSC: the game lists one autosave row first, so list row slot-1 is
  save file slot-1 there; compat.js chose the row by arithmetic and loaded an empty slot on any
  engine (reproduced on the PC with QuickJS). The QuickJS pass got through only because something
  moved the cursor and pressed OK about 12 s later (not explained; on JSC the cursor moved too,
  48 -> 47). compat.js now picks the row whose savefileId() is the slot; mv-coffin and mv-yep
  pass on both engines on the PC.
- Bench, update / render JS p50 per frame (ms), QuickJS -> JSC:
  | game | map | battle |
  |---|---|---|
  | mv-coffin | 5.87 / 4.21 -> 1.61 / 1.23 | (no troop) |
  | mv-yep | 3.87 / 4.03 -> 0.76 / 0.96 | 3.46 / 3.55 -> 1.23 / 1.25 |
  | mz-plain | 3.94 / 9.41 -> 0.83 / 1.95 | 6.29 / 17.35 -> 1.41 / 3.49 |
  | mz-visu | 26.03 / 15.74 -> 4.24 / 3.20 | 11.54 / 27.30 -> 3.99 / 5.64 |
  QuickJS figures match the earlier app runs (JSC-STUDY 14.7): no cost from the review fixes.
- Console check of the new pkg (review fixes) with the fixed compat.js: mv-coffin passes on both
  engines (load row 47 = file 47, loaded, save removed), no errors; the app ends on the game list.
  The allocator check's new-thread line now reads the thread-local's initial value (it read 0 in
  every earlier build): not counted, mimalloc fine either way (JSC-STUDY 13.1).
- Tagged v0.1.0-alpha. Next: the first public alpha list.

### HANDOFF 2026-12-14 (evening) — release 0.1.0-alpha prepared; start here
- History rewritten once before the repository goes public (user decision): the PC tool that
  wrote the string resolver's output to a file and the tracer tool that assembled test projects
  from game files are gone from every commit (kept outside the repo); the mv-coffin notes say
  only "commercial 18+ MV game (user's own copy; codename only)". Rescanned: private patterns,
  machine identity, private addresses, Sony files, firmware details: none.
- README: the two shader compiler modules players supply and where they go (never how to get
  them); memory limit wording. Release scripts: the scan's 192.168 rule needs a digit after it
  (it matched its own description); the source archive finds the `v<version>` tag.
- Console bench figures count only after warm-up: mz-bench's "measuring" line starts the 300
  warm-up frames, so with the default 600/900-frame phases the first 5 s STATS window holds the
  map load and JIT compiles. mz-visu on JavaScriptCore after warm-up: map 55.9, battle 52.8 fps
  (runs L/M with 2700-frame phases: 57.2-57.4 / 54.1-54.5); MV 58.8-59.9 fps on both engines.
- Next: the user publishes the release (notes approved) and makes the repository public when
  they say so.
