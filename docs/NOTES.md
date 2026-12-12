# NOTES: running log of findings, fixes and workarounds

## Phase 0 (2026-12-09): API inventory

### Setup without sudo
- Node 26 LTS from the official tarball (SHA256 checked) in `~/ps4/tools/node`.
- Playwright's Chromium needs libnss3, libnspr4, libasound2t64, which WSL's Ubuntu lacked.
  `apt-get download <pkg>` + `dpkg -x` into `~/ps4/tools/chromium-libs`, then `LD_LIBRARY_PATH`
  (`tracer/env.sh`). No system change.
- Headless Chromium flags for WebGL in WSL: `--enable-unsafe-swiftshader --use-angle=swiftshader
  --ignore-gpu-blocklist`, plus `--autoplay-policy=no-user-gesture-required` and the three
  background-throttling switches.

### Tracer lessons (Chrome behaviour worth knowing for the runtime too)
- Chrome's global prototype chain (Window.prototype, WindowProperties, EventTarget.prototype) is
  immutable: `Object.setPrototypeOf` throws. Feature probes on `window` need the static scan.
- **A Proxy anywhere in the prototype chain of an object with named properties hides them in
  V8.** CSS properties live on each `CSSStyleDeclaration` instance as named properties; with a Proxy
  below `CSSStyleDeclaration.prototype`, `div.style.fontFamily = 'GameFont'` became a JS expando,
  the style attribute stayed empty, Chrome never loaded the font, and MV's boot waited for
  `document.fonts.check('10px "GameFont"')` until YEP's 60 s timeout threw "Failed to load
  GameFont". Fix: no miss-proxy on interfaces with named/indexed getters.
- MV's font loader is a hidden `<div>` with `font-family: GameFont` and a `.` text node: Chrome
  loads an `@font-face` font only when something uses it. Our runtime must start loading
  `@font-face` fonts when such an element is added (or simply at CSS parse time).
- MV/MZ catch exceptions inside `SceneManager.update` and show their own error screen
  (`console.error(e.stack)` + DOM), so `window.onerror` never sees them. The tracer now records
  `console.error(Error)` as a page error, and the bot reports the error screen as `GAME HALTED`.
- Legacy factory functions (`Image`, `Audio`, `Option`) share the real interface's prototype: skip
  them as interface names, or members are recorded twice under different names.
- `page.setContent()` on `about:blank` does not run init scripts; serve a real URL.

### Bot / harness lessons
- MZ: `SceneManager.goto/push` right after `Scene_Map` is created (map still loading) calls
  `Scene_Map.stop()` on a scene without windows → TypeError. Wait until `scene.isActive()`.
- MV: creating a `Window_Message` while `$gameMessage` still holds choices throws in
  `Window_ChoiceList` (contents not created yet). Never force a scene change with a pending
  message; clear it first.
- Some games keep database entries whose images they never ship (Escaped Chasm 2: animation 1
  `TO_BED`, no `img/animations/`). Forcing them halts MV with "Failed to load". The bot only plays
  animations whose files exist.
- PIXI 5 (MZ) and Effekseer pick WebGL2 when available; the PS4 only has WebGL1, so traces run
  with `--disable-webgl2` by default. MZ 1.9 runs fine on WebGL1 (boot, map, menus, battle with
  Effekseer animations, save/load).

### MV freezes forever if Date.now() goes backwards (found via WSL clock steps)
- Symptom: in some traced runs the picture froze (screenshots identical, 0 GL calls per frame) while
  game logic went on (save/load/battle worked). `Graphics._skipCount` was -2146 and falling by 60/s.
- MV 1.6 `Graphics.render` (also YEP_X_CoreUpdatesOpt's copy): renders only when `_skipCount === 0`,
  then sets `_skipCount = Math.min(Math.floor((Date.now() - startTime) / 15), _maxSkip)`; otherwise
  `_skipCount--`. A negative elapsed time makes it negative, and it never returns to 0.
- WSL2 steps the wall clock backwards: measured 7 backward steps in 40 s, worst -6.8 s.
- Tracer fix: the harness pins `Date.now` to `performance.timeOrigin + performance.now()`.
- **Runtime rule:** `Date.now()` is derived from the monotonic clock (wall-clock offset taken once at
  start), so it never decreases, whatever the PS4 clock does (NTP/user changes).

### Findings that shape the design (details in DESIGN.md §2)
- Escaped Chasm's "Bitmap Fonts" plugin calls `require('fs')` unconditionally: it only boots
  under NW.js. The NW.js shim is required.
- MZ 1.9 only uses `VorbisDecoder` (Wasm) when the browser cannot play Ogg; with
  `canPlayType('audio/ogg; codecs="vorbis"')` = yes it streams with `fetch` and uses `decodeAudioData`.
  `vorbisdecoder.js` still instantiates its embedded Wasm at load, and any script error stops
  MZ's `main.js`.
- MZ's `main.js` waits for `effekseer.initRuntime(...)` before `Scene_Boot`; failure shows
  "Failed to load js/libs/effekseer.wasm".
- MV `<video>`: `onerror` is wired to the retry loader ("Failed to load" screen), so a video stub
  must fire `loadeddata` + `ended`, never `error`.
- MV 1.6 writes saves to `www/save/*.rpgsave` (via `path.dirname(process.mainModule.filename)`),
  MZ to `save/*.rmmzsave` (write `*.rmmzsave_`, then `renameSync`, then `unlinkSync`).
- MZ opens IndexedDB via localforage even in NW.js mode.

## Phase 1 (2026-12-09): feasibility spike

### Build
- QuickJS-ng v0.18.0 as a submodule (`third_party/quickjs`, pristine). CMake copies `quickjs.c/.h`
  into the build tree and applies `patches/quickjs/*.patch` there. Only the patched dir is a public
  include path, so the unpatched `quickjs.h` can never shadow it.
- `patches/quickjs/0001-date-now-hook.patch`: `JS_SetDateNowFunc()`, so `Date.now()` / `new Date()`
  come from our clock (real time read once at startup + monotonic time since).
- Every build adds `-ffile-prefix-map=$HOME=/build`. Check: `strings -a <binary> | grep -c /home/`
  must print 0.
- The PacBrew `libSDL2.a` in the toolchain still contains one home path (an assert's `__FILE__` in
  `SDL_render_gles2.c`). Before shipping, rebuild SDL2 with the prefix map.

### WSL2's CLOCK_MONOTONIC runs ~10% fast
- Measured against `CLOCK_MONOTONIC_RAW`, CPU time and `time(1)`, over a 12 s busy loop:
  MONOTONIC 13.40 s, RAW 12.19 s, process CPU 12.18 s, `time(1)` 11.89 s. `CLOCK_REALTIME` runs as
  fast as MONOTONIC and then steps back, which is the backward Date.now step from Phase 0.
- Effect: every benchmark time on WSL was ~10% too long, with scores ~10% too low.
- Fix: the PC build times with `CLOCK_MONOTONIC_RAW` (`src/host/clock.c`). The PS4 build uses
  `CLOCK_MONOTONIC` (FreeBSD ID via the ps4compat `--wrap`).

### Headless harness (`spike/headless.c` + `spike/headless/*.js`)
- Runs the game's real scripts in QuickJS on stub browser objects: null WebGL that parses GLSL
  declarations (PIXI reads attributes/uniforms back), no-op Canvas 2D, fake Web Audio (durations
  read from the Ogg granule position), XHR/fetch/Image/Blob. Effekseer and vorbisdecoder.js are
  substituted with stand-ins (the planned library substitution).
- Virtual time: every frame advances `performance.now()`/`Date.now()` by exactly 1/60 s, so the
  game updates once per frame however long the frame takes; loads complete within the frame.
- Scenario (`scenario.js`, the same for MV and MZ): boot, title, New Game, map walk, menu, battle.
  Key events go to `document`. The last log line shows state: steps, battles won, frame count.
- `MVMZ_PROFILE=1` loads `profile.js`, which wraps game/PIXI/plugin methods (self and inclusive time
  per function). Its overhead roughly doubles the frame time, so read the split, not the total.

### Compatibility findings from the headless runs (the runtime must handle them)
- **Legacy RegExp statics** (`RegExp.$1`-`$9`, `lastMatch`, `leftContext`, ...) are used about 1,400
  times in 43 files of the test games: VisuStella's plugin header, Yanfly's notetag parsing
  (`if (line.match(/<HP COST:[ ](\d+)>/i)) value = parseInt(RegExp.$1)`). QuickJS-ng does not
  have them; notetags then parse as NaN with no error. Fixed in
  `patches/quickjs/0002-legacy-regexp-statics.patch`: every successful built-in match (exec,
  `test`/`match`/`replace`/`split`, the replace-with-empty fast path) records the input and
  capture positions per realm. Getters build the substrings on demand. Test:
  `tests/js/regexp-legacy.js`, whose expected values match V8 (Node).
- **`error.stack` in QuickJS has no `TypeError: message` first line** (V8 has one). MV/MZ log
  `e.stack` in places and get only frames. Plugins that parse the stack may differ; watch for it.
- **IndexedDB:** MZ's `SceneManager.checkBrowser()` throws "Your browser does not support IndexedDB."
  without a truthy `window.indexedDB`, in NW.js mode too. MZ's boot always calls
  `localforage.keys()`. localforage picks its IndexedDB driver only if `IDBKeyRange` also
  exists, otherwise it uses localStorage. So: a placeholder `indexedDB` object plus no
  `IDBKeyRange`, and no IndexedDB implementation is needed.
- **`document.fonts.ready` must resolve to the FontFaceSet itself.** MV keeps the resolved value and
  calls `.check()` on it. Resolving with undefined makes MV wait for GameFont for 60 s and then throw.
- MV's `Scene_Boot` throws "Failed to load GameFont" after 60 s of virtual time. A stuck font load
  shows up as an error, not a hang.

### Build gotcha
- Ninja under WSL can stop with "manifest 'build.ninja' still dirty after 100 tries" after the clock
  steps back. Delete the build dir and reconfigure.

## Engine comparison (2026-12-12): is a JIT engine worth porting? (DESIGN 7, risk 1)

### Method (`tools/bench/`)
- `mz-bench.js` runs before the game's scripts in any host: seeded `Math.random`, one update per
  rendered frame (`SceneManager.determineRepeatNumber = 1`), inputs through `Input._currentState` on
  fixed frames. It times every `SceneManager.updateMain` and every `Graphics._app.render` with a
  real clock, and the time inside WebGL methods (ours: `MVMZ_GL_TIME=1` / `launch.txt` `gl-time`;
  browsers: a JS wrapper on the WebGL prototypes), so render = render JS + render GL. Phases: map
  (start map, walking a square, 300 warm-up + 600 frames), battle (troop 1, HP raised so it does not
  end, OK every 10 frames, 300 + 900 frames). A state checksum per phase shows the hosts ran the same
  thing: battle identical in all hosts; map differs only in `Graphics.frameCount` (frames before the
  hooks go in).
- `bench-chromium.mjs`: Playwright Chromium (V8, `--jitless` = Ignition only) or WebKit (WPE MiniBrowser,
  JSC; `JSC_useJIT=0` = LLInt only). Effekseer is replaced by our runtime's stand-in in every host
  (it would need Wasm, which V8 --jitless lacks); vorbisdecoder.js too under --jitless (unused: Chromium
  plays Ogg). WebKit runs without sudo on libraries extracted to `~/ps4/tools/webkit-libs`
  (`apt-get download` + `dpkg -x`; its `MiniBrowser` wrapper; `PLAYWRIGHT_SKIP_VALIDATE_HOST_REQUIREMENTS=1`).
- `run-all.sh <game> <out> [reps]` runs every host in turn; `summary.mjs <out>` makes the table.
- Timer resolution: Chromium 0.1 ms, WebKit 1 ms (means over 600-900 frames are still usable).
  Render GL is not comparable across hosts (Chromium queues to its GPU process; ours and WebKit
  draw on llvmpipe/software GL synchronously): compare update and render JS only.

### Result: mz-visu, Ryzen 7 7800X3D (WSL2), 2 runs each, ms per frame (out/bench-20261212)
| host | map update | map render JS | map JS | x V8 JIT | battle update | battle render JS | battle JS | x V8 JIT |
|---|---|---|---|---|---|---|---|---|
| ours, Bellard QuickJS -O2 | 3.37 | 2.49 | 5.87 | 2.5 | 2.61 | 2.93 | 5.54 | 2.1 |
| Chromium 159, V8 JIT | 1.58 | 0.72 | 2.31 | 1.0 | 1.90 | 0.77 | 2.68 | 1.0 |
| V8 --jitless | 5.47 | 3.03 | 8.50 | 3.7 | 3.85 | 2.42 | 6.27 | 2.3 |
| WebKit (WPE 2.x), JSC JIT | 1.14 | 0.44 | 1.57 | 0.7 | 2.29 | 0.96 | 3.25 | 1.2 |
| JSC without JIT | 6.11 | 2.72 | 8.83 | 3.8 | 5.26 | 2.91 | 8.16 | 3.1 |
Run-to-run spread ~10%.

### What it says
- QuickJS beats both big engines' interpreters (V8 Ignition 1.1-1.45x slower, JSC LLInt 1.5x
  slower). Without a JIT, changing engines gains nothing.
- A JIT is 1.7-3.7x faster than QuickJS on this workload (V8 2.1-2.5x, JSC 1.7-3.7x), less than the
  10-30x of DESIGN 7: MZ's per-frame code is short, branchy and object-heavy, and much of a frame
  is spent in host calls (WebGL, Canvas 2D).
- On the PS4 (user's figures from run 8, mz-visu map): ~26 ms per update + ~18 ms render. With the
  PC ratios (update /2.1-2.5, render JS /3-3.5) a JIT would give ~11-12 ms per update, so 2 updates
  + render ≈ 22-25 ms + the render's GL share: 30 fps would be within reach **if** the ratios hold
  on Jaguar (2 MB L2 per 4 cores, no L3, vs. the X3D's 96 MB L3; interpreters and JITs suffer
  differently). Executable memory is not the obstacle: PS4 run 3 ran code from an RWX mmap and
  from RW->RX mprotect under GoldHEN (PHASE1-GATE.md; Sony's JIT call is refused, not needed).
  QuickJS's PS4/PC update ratio here (~7.7x) matches the CPUs: Octane with the same engine
  2351 (PC) vs 277 (PS4) = 8.5x.
- Not measured yet: the same benchmark on the console (needed to split the PS4 render into JS and
  GL, and to measure the PS4/PC ratio on identical frames).

### JIT trials (2026-12-12, step 1b): numbers only, nothing integrated
- **quickjs-jit** (Longbridge, MIT, compatible with GPL-3.0): a Rust crate on quickjs-ng 0fdea21
  with a Cranelift tier. Trial build outside the repo (a Rust staticlib shim creating the runtime;
  our engine patches applied on top; hooks kept as a diff in `$MVMZ_WORK/src/`). mz-visu, the same
  bench scenario as the table above, PC, ms per frame (median; the means are dominated by stalls):

  | quickjs-jit build | map update | map render JS | battle update | battle render JS |
  |---|---|---|---|---|
  | compiler off (plain quickjs-ng) | 5.20 | 2.87 | 3.17 | 4.41 |
  | compiler on | 4.44 | 9.90 | 3.23 | 26.5 |
  | (our Bellard QuickJS, table above, means) | 3.37 | 2.49 | 2.61 | 2.93 |

  With the compiler on, compiles block the game thread: frames of 2 s (map) and 25 s (battle);
  the map phase took ~200 s of real time. The JIT's counters at exit: 241 compiled functions
  installed, 2,774 compile failures (2,254 tier-1 rejections, 516 invalid artifacts), 2,556
  functions blacklisted, 16 MB of code. Battle checksums equal with and without: correct, but no gain on
  this workload, and quickjs-ng without the JIT is already slower than our Bellard build. Not
  worth pursuing in this state.
- **JavaScriptCore with JIT on PS4**: feasibility study only, `docs/JSC-STUDY.md` (toolchain,
  ICU, bindings, fallback, memory, ~7-10 weeks with a go/no-go point after ~3).
- **JIT gain microbenchmark** (`spike/jitbench.c`, PC: `build-pc/spike/jitbench`; PS4: launch.txt
  `jit-bench`): three kernels in a QuickJS-style stack interpreter (computed goto), a template
  JIT with an inline cache in an RWX mapping, and native C. PC (clang 18 -O2), ms:

  | kernel | interpreter | template JIT | native |
  |---|---|---|---|
  | arith (loop, 4M) | 29.7 | 11.4 (2.6x) | 0.91 (33x) |
  | props (1024 objects, 2M reads) | 23.1 | 7.5 (3.1x) | 1.33 (17x) |
  | calls (fib 27) | 4.7 | 1.33 (3.5x) | 0.33 (14x) |

  The console run gives the same ratios on Jaguar: if they are smaller there (branch prediction
  of the dispatch costs less, or memory dominates), a JIT gains less on the PS4 than on the PC.

### Step 2 started (2026-12-12)
- STATS name the scene, map, player tile and event count (first line of each interval), and
  report automatic JS collections (count, total, longest pause, heap). mz-visu PC: pauses of
  16-18 ms at 68-103 MB heap, so >100 ms on the PS4.
- GC policy "scene" (test option `gc scene`, PC `MVMZ_GC=scene`): collect at a scene change that
  follows a fade-out (map transfers, battle start/end, title -> map: the screen is black while the
  new scene loads), and let the heap at least double before an automatic collection. mz-visu PC:
  no automatic collection during map or battle; the map -> battle change collected in 20 ms at
  117 MB (most of the heap is live). The user's report (2026-12-12): the sudden drops and stutters
  were momentary, at map changes or when the GC ran. Run 7 also has ~4 minutes of steady 30 fps
  (js ~15.4 ms + an 18 ms swap wait), a separate, slow-scene problem.
- Images decode on the worker pool (`decodeImageAsync`); `<img>` loads arrive a frame later.
- Upload log (`upload-log KB`, PC `MVMZ_UPLOAD_LOG=KB`): names the file of each big upload. On the
  PC the mv-coffin opening reaches 15 MB per frame; the 113 MB frame of run 7 came later in the
  game and needs the console log.
- Menu "When behind" (MZ "smooth"): slow down instead of running extra updates.
- MV 30 fps stretches (run 7): js ~15.4 ms + swap, just over a 16.7 ms frame with two display
  buffers. Test options `pgl-buffers N` and `swap-probe` check whether Piglet's field 0x5C is the
  buffer count and whether 3 buffers keep ~17 ms frames off 30 fps.

### Console runs 8-9 (2026-12-12)
- **mz-visu bench on the PS4** (virtual clock, same scenario as the PC table; ms per frame, means):
  map update 27.8, render 24.1 (JS 18.4 + GL 5.7); battle update 16.0, render 30.9 (JS 16.0 +
  GL 14.9). PS4/PC: update 8.2x (map) and 6.1x (battle), render JS 7.4x and 5.4x. Battle checksum
  equal to the PC; the map checksum's last field differs (930 vs 929; to check). 30 fps needs
  <=33 ms per frame: the map is at ~52 ms, the battle at ~47 ms. With the ~2.3x the PC table gives
  a JIT on game JS, the map would reach ~26 ms and the battle ~29 ms (its GL share is 15 ms):
  an estimate, not a measurement.
- **jitbench on the PS4** (ms; PC ratios in brackets): arith interp 256, JIT 73 (3.5x; PC 2.6x),
  native 12.6 (20x); props 231 / 66 (3.5x; 3.1x) / 12.0 (19x); calls 38 / 9.0 (4.2x; 3.5x) /
  2.5 (15x). A template JIT gains somewhat more on Jaguar than on the PC.
- **Swap probe:** with 2 Piglet buffers (field 0x5C = 2, SDL's default) a frame of 16 ms CPU runs
  at 59.3 fps and one of 17 ms or more at exactly 30.0. With `pgl-buffers 3` the default
  framebuffer reports 3 colour buffers and 16 ms frames hold 59.9 fps, but 17 ms frames still run
  at exactly 30: Piglet's swap waits for a vblank every frame. Next: swap interval 0 and -1.
- **GC on the PS4:** automatic collections of 49-108 ms (load and battle). With `gc scene`: none
  during map or battle play; one collection at the map -> battle change, 118 ms at 117 MB, behind
  the transition. Peak heap 113 MB with and without the policy.
- One frame uploaded 169 MB of textures when the map loaded; `upload-log 4096` logged nothing in
  run 8, so it is many smaller uploads or render-target allocations (zero-filled, counted as
  uploads).
- GL error 0x0501 once per run during startup (mz-visu).
