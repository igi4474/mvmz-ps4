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
