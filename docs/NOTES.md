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
