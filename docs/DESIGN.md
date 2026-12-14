# DESIGN: RPG Maker MV/MZ runtime for PS4

Status: Phase 0 draft, 2026-12-09. Based on the measured inventory in `docs/API-INVENTORY.md`
(4 games, 8 traced runs: MV 1.6.1 ×3 incl. 38 Yanfly plugins, MZ 1.9.0 with 10 VisuStella plugins).
Working name in this document: **the runtime**. Repo name and licence are still open (see the end).

## 1. Goal and non-goals

- Run RPG Maker **MV and MZ** games on PS4 with the game's own JavaScript **unmodified**: core
  scripts, plugins and the bundled `pixi.js`. The runtime implements the browser and NW.js APIs that
  this code uses: nothing more, everything it uses measured (inventory), not guessed.
- One runtime for MV (PIXI 4.x, MV ≤ 1.5: PIXI 2.x) and MZ (PIXI 5.3).
- Behave like the **Windows NW.js build** of the game: saves go to `save/` next to `index.html`,
  so PC and PS4 saves are interchangeable both ways.
- Non-goals for the first alpha: a general web browser, CSS layout, WebGL2, workers, video decoding
  (stubbed), network access, the developer console.

## 2. What the measurements say (summary of API-INVENTORY.md)

| area | what games actually use | consequence |
|---|---|---|
| WebGL | WebGL1 only for MV; MZ's PIXI 5 and Effekseer **prefer WebGL2** and fall back to WebGL1 + extensions (`OES_vertex_array_object`, `OES_element_index_uint`, `ANGLE_instanced_arrays`, `WEBGL_draw_buffers`, ...). ~77 WebGL1 entry points. Uploads always `RGBA/UNSIGNED_BYTE` from canvas/image with `UNPACK_PREMULTIPLY_ALPHA_WEBGL=true`, never flip-Y. | Expose **WebGL1 only** (Piglet is GLES2). Premultiply on the CPU at upload. Advertise only extensions we really implement. Tracer runs with WebGL2 disabled to see the PS4 path. |
| Canvas 2D | Every MV/MZ `Bitmap` is a 2D canvas: fillRect, clearRect, drawImage (9-arg, canvas→canvas 49k), linear gradients, arc, fillText+**strokeText** (outlined text, `lineJoin=round`), measureText, getImageData (18k, `getPixel`), putImageData, save/restore, globalAlpha. Composite ops: source-over, **lighter, difference, saturation, copy, source-atop, destination-in, multiply** (MV `adjustTone`, blends). Fonts: `28px GameFont, ...` (MV), `rmmz-mainfont/numberfont` (MZ). | Software canvas on **pixman** (has every one of those Porter-Duff and HSL/separable blend ops natively) + **FreeType** glyphs and stroker. See §5.3. |
| Text | MZ: avg up to ~60 `fillText` (each also stroked) per frame in menus, peaks ~500; ~20k `measureText` calls (widths only). | Glyph cache + exact advances matter more than raw speed. |
| Images | `new Image()` + `src` = png (also `.rpgmvp`/`.png_` decrypted by game JS → `Blob` → `blob:` URL), `naturalWidth/Height`, `onload/onerror`, `crossOrigin`. | PNG (+JPEG) decoder, Blob store, `URL.createObjectURL`. |
| Loading | MV/MZ: `XMLHttpRequest` (`GET data/*.json` with `overrideMimeType`, `arraybuffer` for encrypted assets). MZ audio: **`fetch` + `response.body.getReader()`** (streaming). `TextDecoder` (utf8, utf-16le). | XHR + fetch/Response/ReadableStream over local files. |
| Audio | MV and MZ: Web Audio only. `AudioContext`, `decodeAudioData` (Ogg; MZ also feeds partial buffers), `AudioBufferSourceNode` (loop, loopStart/End, playbackRate), `GainNode`, `PannerNode` (`equalpower`, `setPosition`), `AudioParam.setValueAtTime/linearRampToValueAtTime`, `currentTime`, `state`. `canPlayType('audio/ogg; codecs="vorbis"')`. | Small Web Audio graph mixed on the SDL audio thread; Ogg via libvorbis. See §5.5. |
| WebAssembly | MZ only: `effekseer.wasm` (Effekseer for WebGL 1.70b) and stb_vorbis embedded in `vorbisdecoder.js`. MZ uses `VorbisDecoder` **only when the browser can't play Ogg** (Safari). | No general Wasm engine at first: **native replacements behind the same JS API** (§5.7). |
| Storage | NW.js mode (= our runtime): saves via `fs.writeFileSync/readFileSync/existsSync/mkdirSync`, MZ also `renameSync/unlinkSync` (writes `*.rmmzsave_` then renames). MZ opens IndexedDB through **localforage** in both modes. `localStorage` only in browser mode. | NW.js `fs`/`path` shim over the real game folder; file-backed `localStorage`; **no IndexedDB**: localforage falls back to its localStorage driver (to verify in Phase 2). |
| NW.js | `require('fs'|'path'|'nw.gui')`, `process.mainModule.filename` (save path), `process.platform/argv/versions/hrtime/on`, `nw.App.argv`, `nw.Window.get()`, the Node `global` object (PIXI 4 writes `global.PIXI` and rAF on it). One game (Escaped Chasm) **needs** NW.js: its Bitmap Fonts plugin calls `require('fs')` unconditionally and does not even boot in a plain browser. | The NW.js shim is required, not optional. |
| Input | `navigator.getGamepads()` (64k calls; `buttons[i].pressed`, `axes`, `index`, `connected`, `id`), keyboard `keyCode` + `ctrl/altKey`, mouse/pointer/wheel events. | Gamepad API "standard" mapping from SDL GameController. Keyboard events only on PC builds. |
| Fonts | MV: `@font-face` in `fonts/gamefont.css` + `document.fonts.check('10px "GameFont"')` (boot waits for it). MZ: `new FontFace(name, url(fonts/*.woff))` + `load()` + `document.fonts.add()`. | CSS `@font-face` parser for the game's own CSS file + FontFace API. WOFF1 via FreeType+zlib. |
| JS engine | `Number.prototype.toLocaleString("en-US", {...})` 18k calls (gold/number display), `localeCompare`, ES2017+ syntax (MZ). No Intl objects constructed. | QuickJS-ng has no Intl: implement `toLocaleString`/`localeCompare` minimally in C (§5.9). |
| DOM | `createElement` (div, canvas, img, video, script, p), `appendChild`, `getElementById`, `style.*`, `id`, `innerHTML` (error printer), `getBoundingClientRect` (942), `document.body/head/title/visibilityState/hasFocus`, fullscreen probes (`webkitRequestFullScreen`, ...), `window.innerWidth/Height`, `resizeBy/moveBy` (YEP Core Engine), `scrollTo`. | A tiny DOM: element objects with attributes and style bags, **no layout**; only canvas/img/video/script have behaviour. |

Per-frame load (§14 of the inventory; SwiftShader timings are meaningless, counts are not):

| | GL calls/frame | draws/frame | 2D calls/frame | texture px uploaded/frame (avg) |
|---|---|---|---|---|
| MV map (Escaped Chasm, Yanfly test) | 100–200 | 5–10 | 0–30 | 1k–20k (peaks 1–30 M on scene changes) |
| MZ map/menus (VisuStella) | 300–600 | 25–55 | 20–270 | map 7k–120k, menus 330k–560k (peaks ~45 M on scene changes) |

So the GPU side is light (tens of draws), but **MZ re-uploads canvas-backed bitmaps a lot** (window
contents, text): upload cost and Piglet's upload hazard (§5.2) are the graphics risk, not draw count.
The big unknown is **JS execution speed** in an interpreter on the PS4's Jaguar CPU: Phase 1 measures it.

## 3. Architecture

```
            game JS (rpg_*/rmmz_*.js, plugins, pixi.js, libs)        <- unmodified
   ─────────────────────────────────────────────────────────────────────────────
   JS bindings (C, QuickJS-ng API)                                    <- this project
   window/document/DOM-lite │ WebGL1 │ Canvas2D │ Image/Blob/URL │ XHR/fetch │
   Web Audio │ Gamepad/keyboard │ FontFace/@font-face │ Storage │ NW.js (fs, path,
   process, nw) │ library substitutes (effekseer, VorbisDecoder) │ toLocaleString
   ─────────────────────────────────────────────────────────────────────────────
   native services: event loop (rAF on vsync, timers, microtasks, I/O completions),
   file layer (case-insensitive lookup, buffered reads), decoder thread pool,
   GL state shadow + upload ring, pixman/FreeType canvas, audio mixer
   ─────────────────────────────────────────────────────────────────────────────
   platform: SDL2 (window, GL context, audio, game controller) + Piglet GLES2
   PS4 layer from mkxp-z-ps4/easyrpg-ps4: picker, touchpad menu, settings, error
   screen, klog, fake-pkg, musl fixes (pthread sizes, clock IDs, malloc_usable_size)
```

- **Language:** C11 for bindings and services (QuickJS is C; fewer toolchain surprises), C++17 only
  where a library needs it (Effekseer native runtime, optional HarfBuzz).
- **Single JS thread** (like a browser main thread). Decoders (PNG/JPEG/Ogg) and file reads run on a
  small worker pool; results come back as event-loop tasks, so `onload` timing stays browser-like.
- **Same code on PC (Linux/WSL) and PS4**: `platform/pc` and `platform/ps4` differ only in startup,
  paths, logging and the PS4 menu. Everything is tested on PC first.

### 3.1 Event loop and frame pacing

- `requestAnimationFrame` callbacks run once per presented frame (vsync 60 Hz), with a
  `DOMHighResTimeStamp` from a monotonic clock (FreeBSD clock IDs on PS4: reuse the mkxp-z wrappers).
- `Date.now()` = wall-clock offset taken once at start + monotonic clock, so it **never goes
  backwards**: MV 1.6's frame-skip logic stops rendering forever after a backward step (NOTES.md).
- Order per frame like Chrome: timers due → rAF callbacks → render/present → microtasks after every task.
- Promise jobs: QuickJS `JS_ExecutePendingJob` drained after each task (microtask checkpoint).
- MV/MZ run their logic from rAF with a fixed-step accumulator; if a frame takes longer than 16.7 ms
  they run several logic steps in the next frame. Watch for this spiral in Phase 1/6 profiling.

### 3.2 Script loading (and a bytecode cache, planned, not built)

- `index.html` is read with a tiny purpose-built parser: `<script src>`, `<link rel=stylesheet>`,
  inline `<script>`/`<style>`, `<body>` attributes. MZ's `main.js` then adds `<script>` elements
  itself; appending a script element loads and runs it asynchronously with `onload`/`onerror`.
- Each script is compiled with QuickJS and run as a classic script (global scope, `document.currentScript` set).
- **Bytecode cache: planned, not built.** Nothing is cached today: every script, resolved
  (src/js/strres.c) or not, is compiled from source at each start and never written to disk. The
  plan, should load times need it (same safety rules as the mkxp-z iseq cache):
  `/data/<app>/cache/<game>/<runtime-build-id>/<hash-of-path+source>.qjsbc`,
  written as temp file + `fsync` + `rename`; versioned folder per runtime build; cleanup only strictly
  inside `cache/<game>/` (hostile-path tested); kill switch `/data/<app>/no-bytecode-cache`.
  Source hash includes the bytes, so a patched plugin recompiles.

### 3.3 Paths, files, NW.js identity

- Game folder on PS4: `/data/<app>/games/<game>/` (layout like a Windows deployment: `www/` or flat).
- Built: the game's user folder (`/data/<app>/user/<game>` on PS4, `--user` on PC) is drive `C:` of
  its Windows paths (`os.homedir()`, `%APPDATA%`); `path.*` handles drive letters as Windows does,
  and `fs` maps `C:` to the user folder and other drives below it. Whatever path a plugin builds
  from `os.homedir()`, `process.env.APPDATA`, `nw.App.dataPath` or the game folder, writes land
  inside `/data/<app>/` or are refused (`tests/api/saves.js`, run with the PS4 layout and with the
  user folder inside the game folder).
- `process.mainModule.filename` = `<game>/[www/]index.html` (real path), so MV/MZ compute
  `save/` themselves: **PC saves copied into `save/` just work, and vice versa.**
- File lookup is case-insensitive with a per-folder cache: games ship from Windows and mix cases.
  Measured: Escaped Chasm's Bitmap Fonts plugin loads `Fonts/Bitmap Fonts/...` from a `fonts/` folder.
- Encrypted assets (`.rpgmvp/.rpgmvo/.png_/.ogg_`) need nothing special: the game's own JS
  decrypts them (XHR arraybuffer → Blob → `blob:` URL), which the inventory confirms.

### 3.4 Phase 2 decision: the DOM layer is JS, the services are native

The architecture above lists the window/document/DOM-lite, XHR/fetch and NW.js shim among the C
bindings. Phase 2 builds them as an embedded JS prelude (`src/dom`, `src/nwjs/nwjs.js`, ...,
compiled into the executable by `cmake/embed-js.cmake`) on top of native services in C: the event
loop (`src/js/loop.c`), the file layer (`src/net/files.c`), fs (`src/nwjs/fs.c`), text codecs,
image decoding, WebGL. Reasons: these objects are called a few times per frame at most (the hot
paths are WebGL, Canvas 2D and audio, which stay native), browser semantics (event dispatch,
script ordering, Node's error shapes) are far shorter and easier to get right in JS, and the
prelude compiles in about 8 ms on PC. If profiling on the PS4 shows a prelude function in a hot
path, it moves to C then (Phase 6).

## 4. Libraries and licences

| purpose | library | licence | notes |
|---|---|---|---|
| JS engine | **QuickJS-ng** | MIT | interpreter, ES2023, bytecode serialisation for the cache |
| platform | SDL2 (PacBrew PS4 port, as in mkxp-z) | zlib | window, GLES2 context, audio, GameController |
| 2D compositing | **pixman** | MIT | already built for PS4 (`~/ps4/src/deps`) |
| glyphs | **FreeType** (FTL option) | FTL (BSD-style, credit in docs) | already built; WOFF1 needs zlib; stroker for `strokeText` |
| text shaping (optional) | HarfBuzz | MIT | only if Latin kerning/complex scripts need it to match Chrome |
| PNG / JPEG | libpng, libjpeg-turbo (or stb_image) | libpng / IJG+BSD | libpng already built |
| zlib | zlib | zlib | |
| Ogg Vorbis | libogg + libvorbis | BSD-3-Clause | already built |
| MZ effects | **Effekseer native runtime** (EffekseerForNative + GL renderer, GLES2) | MIT | replaces effekseer.wasm, §5.7 |
| Wasm (fallback only) | WAMR (interpreter) | Apache-2.0 WITH LLVM-exception | only if a plugin needs real Wasm |
| fallback CJK font | Noto Sans CJK / Source Han Sans | SIL OFL 1.1 | redistributable; MV/MZ ship their own M+ fonts |
| video (later) | libwebm + libvpx | BSD-3-Clause | not in the alpha |

All dependencies are permissive, so the project licence is free to choose (question at the end).
Third-party sources go in as **separate commits or submodules** (needed for clean Ultrareview diffs).

**Evaluated and not chosen:** canvas_ity (ISC): one header, good path rasteriser, but it blends in
linear light (gamma-correct), which Chrome does not, so anti-aliased edges and text differ; it only
reads TrueType `glyf` fonts (no CFF/WOFF); it lacks `difference/saturation/multiply`. pixman+FreeType
cover all measured ops and font formats, and are already cross-compiled.

## 5. Components

### 5.1 WebGL1 on GLES2 (Piglet)

- Objects (`WebGLTexture`, `WebGLBuffer`, ...) are JS objects wrapping GL names; `getParameter`,
  `getActiveUniform/Attrib`, `getShaderPrecisionFormat`, `getContextAttributes` answered from a
  **state shadow** (also lets us skip redundant GL calls: MV issues ~170k `scissor`/`SCISSOR_TEST`
  toggles per 5 minutes).
- `UNPACK_PREMULTIPLY_ALPHA_WEBGL`: premultiply on the CPU during upload (canvas pixels are already
  premultiplied internally, so canvas→texture uploads become plain copies). `UNPACK_FLIP_Y_WEBGL`:
  flip on the CPU (measured: never set true, keep it simple). `UNPACK_COLORSPACE_CONVERSION`: ignored.
- `OES_vertex_array_object`: emulated if Piglet lacks VAOs (mkxp-z notes say Piglet exports
  `glGenVertexArrays`; check in Phase 1). `OES_element_index_uint`: only if Piglet supports it (MZ
  Effekseer uses 32-bit indices: the native Effekseer replacement avoids that path). Other extensions
  are **not advertised**, so PIXI/Effekseer pick their basic paths.
- `MAX_TEXTURE_IMAGE_UNITS`: report Piglet's real value; PIXI builds its batch shader with one
  branch per unit, so a smaller value also means smaller shaders (Shacc memory, §7).
- Shaders: WebGL GLSL ES 1.00 → GLES2 GLSL ES 1.00 is a pass-through plus fixes (default precision,
  `#extension` lines removed, later-GLSL keywords renamed). `mediump`/`lowp` become `highp` when the
  GPU has a 32-bit fragment highp: desktop Chrome runs every float at 32 bits and games are tested
  there (a 16-bit mediump broke MZ tilemaps with mipmapped atlases). Planned, not built: programs
  cached as binaries (`glGetProgramBinary` exists in Piglet), keyed by source hash.
- Zero-size `bufferData/bufferSubData/texImage2D` are guarded (Piglet crash, mkxp-z patch 0010).
- The game canvas renders into an FBO at the game's resolution (816×624 MV default, MZ settings);
  the frame is scaled/pillarboxed to the 1920×1080 window. **The SDL window is never resized**
  (mkxp-z lesson: losing the GL context). `canvas.width/height` changes only resize the FBO.
- `readPixels` (MV snapshots for menus/save thumbnails) works on the FBO.
- `webglcontextlost`/`restored`: never fired.

### 5.2 Piglet upload hazard (known from mkxp-z)

Piglet does not keep queued draws referencing a texture's *old* contents when `TexSubImage2D`/
`TexImage2D` overwrites it in the same frame (desktop GL guarantees this). MV/MZ upload a canvas
into a texture, draw, change the canvas, upload again, draw again within one frame (window
contents, text). **Design:** WebGL texture objects are *versioned*: an upload to a texture that has
already been drawn from in the current frame goes to a fresh GL texture name from a per-size pool;
the JS object points to the new name, the old one returns to the pool after the frame's fence. No
`glFinish` (on Piglet it waits roughly one frame).

### 5.3 Canvas 2D (software)

- Backing store: premultiplied ARGB32 pixman image per canvas; `width/height` set clears it.
- State stack (`save/restore`): transform (measured: translate/scale rarely; support full affine),
  clip (rect clip for now), globalAlpha, globalCompositeOperation, fill/stroke style, line width/join,
  font, textAlign, textBaseline, imageSmoothingEnabled.
- Ops: `fillRect/clearRect/strokeRect`, `drawImage` (3/5/9 args; source canvas, image or video stub)
  with pixman scaling filters (nearest when `imageSmoothingEnabled=false`), linear gradients
  (pixman gradients), `beginPath/arc/fill` (circles for MV gauges/buttons; polygonised path →
  pixman rasterisation), `getImageData/putImageData` (un/premultiply like Chrome: lossy for low
  alpha, matches Chrome's rounding), composite ops mapped 1:1 to pixman ops (`lighter`=ADD,
  `copy`=SRC, `difference`, `saturation`=HSL_SATURATION, `multiply`, `source-atop`, `destination-in`).
- Text: FreeType at the requested pixel size, glyph bitmap cache per (face, size), `strokeText` via
  `FT_Stroker` with round joins (MV/MZ outline text uses `lineJoin=round`, width 3–4 px),
  `maxWidth` horizontal squeeze like Chrome, `textAlign` left/center/right, `textBaseline`
  alphabetic (only one measured). `measureText().width` = sum of advances (+ kerning if the font
  has it and Chrome applies it). Font fallback chain: CSS family list → registered faces → bundled
  CJK font.
- Differential tests compare our canvas output and text metrics with Chromium (§8).

### 5.4 Images, Blob, URL, XHR, fetch

- `Image`/`HTMLImageElement`: decode on the worker pool, then `onload` (or `onerror`) as a task;
  `width/height/naturalWidth/naturalHeight/complete`. Built: decoded RGBA stays straight (not
  premultiplied), as WebGL uploads expect with `UNPACK_PREMULTIPLY_ALPHA_WEBGL` off (its default;
  RPG Maker turns it on, raw WebGL plugins and data textures do not). Canvas 2D makes a premultiplied
  copy the first time it draws an image and keeps it on the image (`__pm`), so only images canvas
  draws pay for it (review checkpoint 1, finding 5).
- `Blob` (from ArrayBuffer parts), `URL.createObjectURL/revokeObjectURL` with an in-memory store.
- `XMLHttpRequest`: local files only; `responseType` '' / 'json' / 'arraybuffer' / 'text',
  `overrideMimeType`, `status` 200/404, async `onload/onerror/onreadystatechange`; sync mode too (some
  plugins). `fetch` → `Response` with `ok/status/arrayBuffer()/json()/text()` and `body.getReader()`
  (MZ streams audio; one chunk is fine). `TextDecoder` utf-8/utf-16le, `TextEncoder`, `atob/btoa`.

### 5.5 Web Audio subset

- Graph: `AudioBufferSourceNode` → `GainNode`/`PannerNode`/`StereoPannerNode` → destination
  (other node types pass their input through, logged once); `AudioParam` with `value`,
  `setValueAtTime`, linear and exponential ramps, `setTargetAtTime`, cancel. Rendered in 128-frame
  blocks at 48 kHz by the audio thread (`mvmz_audio_render`; on PC the frame pump renders to the
  clock). Built: one mutex shared by the JS thread and the render (calls are short; a lock-free
  queue only if PS4 measurements show contention). `currentTime` from the mixer clock. MV never
  disconnects its per-sound nodes, so finished sources and empty chains nobody references are pruned.
- `decodeAudioData`: Ogg Vorbis (libvorbis), in a task on the JS thread (built; the worker pool
  if PS4 decode times call for it). **Memory:** Chrome stores decoded
  audio as 32-bit float; a 3-minute stereo BGM is ~60 MB that way. Our `AudioBuffer` keeps 16-bit
  PCM (or stays compressed and streams for long buffers), and builds float data only if JS calls
  `getChannelData`.
- `canPlayType`: `probably` for Ogg Vorbis, `''` for mp4/m4a, so MV picks `.ogg` and MZ uses the
  native decode path (no `VorbisDecoder`).
- `HTMLAudioElement`: minimal (some plugins use `new Audio()` for jingles); same mixer.
- `stbvorbis.js`/`stbvorbis_stream.js` (Ogg in Wasm inside a Worker, used by AudioStreaming.js) are
  replaced by name with the same API on the native decoder (§5.7).
- The PS4 menu volume and focus loss act on the destination gain.

### 5.6 Input

- `navigator.getGamepads()` returns one "standard" gamepad from SDL GameController: buttons 0–16,
  axes 0–3, `connected`, `index`, `id`, `mapping="standard"`, `timestamp`. DS4: Cross=0 (ok),
  Circle=1 (cancel), Square=2 (shift), Triangle=3 (menu), L1/R1=4/5 (page), Options=9, d-pad 12–15.
  `gamepadconnected` event at start. Built: up to four pads; the platform fills `MvmzPad` per frame
  (`MvmzPlatform.pads`), the runtime sends changes to the prelude's `setGamepad`. PS4: the launcher's
  main thread samples SDL GameControllers (L2/R2 analogue as buttons 6/7).
- Touchpad click opens the **runtime menu** (pause, volume, scaling, quit), as in mkxp-z-ps4.
- PC builds also send keyboard/mouse events (for tests and differential runs).

### 5.7 MZ: Effekseer and VorbisDecoder (library substitution)

The runtime recognises specific **library files** (not game code) by path + content hash/version
string and can load a native implementation with the same JS API instead:

- `js/libs/effekseer.min.js` (+ `effekseer.wasm`): a native `effekseer` object backed by the
  Effekseer C++ runtime with its GLES2 renderer, sharing our GL context. Measured API surface used by
  MZ core: `initRuntime`, `createContext`, `init(gl)`, `setRestorationOfStatesFlag`, `loadEffect`,
  `releaseEffect`, `play`, `stopAll`, `update`, `beginDraw/drawHandle/endDraw`,
  `setProjectionMatrix/setCameraMatrix`, handle `setLocation/setRotation/setScale/setSpeed/stop/exists`
  (+ `setAllColor`, etc. from plugins, to check). After Effekseer draws, our GL state shadow is
  invalidated. Effect files (`.efkefc`) differ between MZ versions (1.0 → 1.9): check the oldest.
- `js/libs/vorbisdecoder.js`: not needed for decoding (we say yes to Ogg), but it runs at load and
  instantiates its embedded Wasm, and any script error stops MZ's `main.js`. Substitute a tiny native
  `VorbisDecoder` stub (or a real native decoder with the same API, cheap since libvorbis exists).
- Unknown `.wasm` in plugins: log clearly; WAMR (interpreter) is the fallback plan if a real game needs it.

### 5.8 NW.js shim

- `require`: `fs` (sync + callback + promises subset over the real filesystem, restricted to the game
  folder and its `save/`; anything else is refused and logged), `path` (posix), `os` (minimal),
  `nw.gui`; unknown modules throw like Node (`Cannot find module`) and are logged once.
- `process`: `platform` (`win32`, since games ship from Windows and some plugins branch on it),
  `mainModule.filename`, `argv`, `env`, `versions.node/nw` (NW.js 0.29-like), `hrtime`,
  `nextTick`, `on/once` (stored, `exit` fired on quit), `cwd`, `memoryUsage`.
- **Windows user profile on drive `C:`.** Commercial games keep saves and logs under
  `%APPDATA%` and build those paths Windows-style (some rebuild them part by part from the drive
  letter, which only works with one). So `process.env` is a Windows environment (names read
  without regard to case): `USERPROFILE=C:\Users\player`, `APPDATA`, `LOCALAPPDATA`, `TEMP`,
  `os.homedir()/tmpdir()`, and `fs` maps `C:\` to the game's user folder on disk
  (`MvmzRuntimeConfig.user_dir`; PS4: per game under `/data/mvmz-ps4/`, PC: `--user DIR`). Other
  drive letters are empty folders inside it. Game files keep their real (posix) paths.
- `zlib` (one-shot sync and callback forms; streams not yet) on stb's zlib coder; `crypto` hashes
  (md5, sha1, sha2), HMAC, PBKDF2, random bytes; ciphers not yet (logged `ENOSYS`).
- **Native addons** (`.node`) cannot load; `require` throws `ERR_DLOPEN_FAILED`. Greenworks (the
  Steamworks addon many games ship) gets a stand-in that answers like the real addon on a PC
  without Steam: not running, `initAPI()` false, achievements fail through their callbacks. It
  never claims that Steam is running: a game that refuses to start without Steam (a deliberate
  copy-protection check) does not start here either.
- `global` = a separate object like Node's global, with `window` pointing at the window (PIXI 4
  and some plugins write to `global`).
- `nw.Window.get()`: `on('close')`, `close`, `focus`, `title`, `showDevTools` (no-op),
  `enterFullscreen/leaveFullscreen/isFullscreen`, `width/height` (game size), `moveTo/resizeTo` no-ops.
  `nw.App.argv`, `nw.App.manifest` (from package.json), `nw.App.quit()` → runtime quit.
- `Buffer`: from/alloc/toString/concat/byteLength, enough for save code and common plugins.

### 5.9 JS engine extras

- `Number.prototype.toLocaleString(locale, options)` and `Intl`-less formatting: grouping and
  fraction digits for `en-US` (measured) and a small table of common locales; `String.localeCompare`
  as code-point compare with a basic case fold; `Date.toLocale*String` simple formats.
- `window.onerror` and our own uncaught-exception path feed the on-screen error screen + klog
  (MV/MZ also print their own error screen through the DOM `innerHTML`: rendered by us as text).

### 5.10 Fonts

- `@font-face` parsed from the game's CSS files only (family, `src: url(...)`, format), loaded lazily
  on first use or by `document.fonts.load/check` (MV boot waits on `check('10px "GameFont"')`).
- `FontFace(name, source)`, `load()` → Promise, `document.fonts.add/check/ready`.
- WOFF1 (MZ fonts are `.woff`) via FreeType with zlib; WOFF2 needs brotli (rare; add if a game needs it).
- Fallback: bundled OFL CJK font for glyphs missing from the game's fonts.

### 5.11 Video

- `<video>`: `src`, `load()`, `play()` (returns a resolved Promise), `paused`, `volume`,
  `width/height`. **Stub:** after `load()` fire `loadeddata`, then `ended` on the next frame. Not
  `error`: MV routes video errors into its retry/"Failed to load" screen. Real WebM later (libvpx).

### 5.12 PS4 integration (reuse from mkxp-z-ps4 / easyrpg-ps4)

- Game picker over `/data/<app>/games/*/` (detect MV by `js/rpg_core.js`, MZ by `js/rmmz_core.js`,
  with or without `www/`), touchpad menu, settings file, error screen, klog logging, fake-pkg build.
- Shader compiler modules: `libScePigletv2VSH.sprx` and `libSceShaccVSH.sprx` looked up in
  `/data/<app>/modules/` first, then `/data/mkxp-z/modules/`, so users don't copy them twice.
- Only writes inside `/data/<app>/` (saves inside the game folder there, cache, logs, settings).
- Built (Phase 4): `src/platform/ps4/launcher.c` shows the **game picker** (`src/ui/picker.c`),
  then runs the chosen game; `/data/<app>/launch.txt` (a folder name) still starts a game directly
  for test runs. Log in `/data/<app>/log.txt` and klog. The runtime runs on a 16 MB-stack thread
  holding the GL context; SDL audio at 48 kHz pulls the picker music or the mixer.
  - UI drawing (`src/ui/ui_gl.c`): one GLES2 shader (SDF rounded rects with gradients, borders,
    soft shadows; FreeType text as cached alpha textures; RGBA images), 1920x1080 design space,
    transform/opacity stack for the transitions. Fonts: Inter (OFL) from the package's `fonts/`,
    WenQuanYi Micro Hei as CJK fallback for game titles (packaged from the mkxp-z checkout).
  - Picker: carousel of `games/*/` (title from `data/System.json`, else `package.json`, else the
    page `<title>`, else the folder; MV/MZ badge; `icon/icon.png` or a generated tile), last played
    first; per-game FPS limit and confirm button set right there; folders that are not games are
    listed with a note. Generated ambient music (`src/ui/music.c`: synthesised at run time, so no
    recording and no licence), quieter with the global volume, off with `music=0`.
  - In-game menu (`src/ui/menu.c`): **touchpad press** (or L3+R3) inside the present overlay hook
    (`mvmz_webgl_present_ex`, WebGL state kept): the frozen frame behind a glass panel; game, audio
    and the game clock (`mvmz_runtime_pause_clock`) paused; Resume, FPS limit, volume, screen
    scaling (fit smooth, fit sharp, integer, stretch), FPS counter corner, confirm button, quit to
    game list (writes `show-picker` and restarts the app with `sceSystemServiceLoadExec`), quit.
    Buttons held when it closes are not passed to the game until released.
  - Settings (`src/ui/settings.c`): `settings.ini` (volume, screen, fps_counter, music),
    `settings/<game>.ini` (fps_limit, confirm), `history.txt` (last played); written via rename.
  - Error screen: a game that stops with an error shows the last log lines, then the game list.
  - Tests: `tests/ui/ui_shots.c` drives picker and menu with scripted buttons on virtual frames,
    writes screenshots and checks the saved settings and results.
- Built: **STATS lines** every 5 s on PS4 (`--stats SEC` on PC, `src/js/stats.c`): frame times
  (mean, p50, p99, max, frames over 16.7/33.3 ms), JS and present time; texture and buffer upload
  bytes per frame; Canvas 2D text time per frame; image decodes; sound decodes (count, total,
  longest), streamed decoding on the audio thread; audio render per device call (mean, longest
  against the audio it made, late calls = audible gaps).
- **FPS limit slider** (user request, 2026-12-10; built in Phase 4: swap interval 1/2/3/4 when the
  driver takes it, else timed presents), in the game picker (default for the game, saved
  per game in the settings file) and in the in-game menu (changes it live, saved the same way).
  Steps at divisors of the 60 Hz refresh so frames stay even (60 / 30 / 20 / 15, maybe "unlocked"
  for >60 Hz output later). The limit throttles rendering and presents; what happens to game logic
  depends on the engine, and the menu text must say so honestly:
  - MV: `SceneManager.updateMain` runs as many updates as the elapsed time needs (up to 15 per
    frame), so game speed stays real-time as long as the updates fit the frame.
  - MZ: `determineRepeatNumber` runs at most 2 updates per rendered frame. A 30 fps lock therefore
    means 2 updates + 1 render per 33.3 ms frame, which only keeps real-time speed where one update
    costs less than ~13 ms on the PS4 (render included). Heavier MZ games (big plugin sets) cannot
    keep up at 30 fps: they run in slow motion (game speed = 2 updates per frame / 2 frames of real
    time needed), and a lower lock makes that worse, not better (still max 2 updates per frame).
    For them the lock mainly evens out frame pacing; it does not restore game speed.

## 6. Module layout (repo)

```
src/js/          QuickJS glue, script loader, string resolver, event loop, error reporting
src/dom/         window, document, elements, events, CSS @font-face + style bags, html loader
src/webgl/       WebGL1 binding, state shadow, texture versioning, shader fixups/cache, extensions
src/canvas/      Canvas 2D on pixman, paths, gradients, image data
src/text/        FreeType faces, glyph cache, layout/metrics, FontFace, fallback
src/media/       image decode, Blob/URL store, video stub
src/net/         XHR, fetch/Response/ReadableStream, TextDecoder/Encoder, file layer
src/audio/       Web Audio graph, mixer, Ogg decode, AudioBuffer storage
src/input/       Gamepad API, keyboard/mouse (PC)
src/nwjs/        require, fs, path, os, process, global, nw.*, Buffer
src/libsubst/    effekseer native binding, VorbisDecoder stub
src/intl/        toLocaleString, localeCompare
src/platform/    pc/ and ps4/ (startup, paths, logging, picker, menu, settings, error screen)
third_party/     quickjs-ng, pixman, freetype, ... (submodules or separate commits)
tests/api/       small JS tests with expected results, run by the PC build (Phase 2)
tests/diff/      differential testing vs Chromium (screenshots, text metrics) (Phase 3)
tools/tracer/    the Phase 0 tracer (Playwright), reused for differential runs
docs/            DESIGN, API-INVENTORY, STATUS (HANDOFF on top), NOTES
```

## 7. Risks

1. **JS speed (biggest).** QuickJS is a plain interpreter; MV/MZ do their per-frame logic, PIXI scene
   traversal and matrix math in JS. On a desktop JIT this is roughly 1–3 ms/frame (estimate, not measured yet); an interpreter is
   typically 10–30× slower than a JIT on such code, and the PS4's 1.6 GHz Jaguar is ~3–4× slower
   than a desktop core. That range spans "fine" to "showstopper", hence Phase 1 measures it first.
   Options if too slow, in order: (a) profile and fix runtime overhead (property access on host
   objects, bindings, GC settings); (b) native fast paths for hot *library* functions with identical
   semantics (PIXI matrix/transform/batching code, tilemap) chosen by profile, the same substitution
   mechanism as §5.7; (c) cap logic catch-up and render at 30 fps; (d) investigate JIT availability
   for homebrew (out of scope unless needed).
2. **Piglet quirks:** the upload hazard (§5.2); Shacc running out of memory on large shaders (mkxp-z
   had to drop a 13.9 KB shader). Measured here: the largest shader source is 2.5 KB in MV (PIXI 4
   batch shader for 32 texture units) and 4.4 KB in MZ (Effekseer, WebGL1 path), 31–39 unique sources
   per game. Program binary cache + a smaller `MAX_TEXTURE_IMAGE_UNITS` keep this in check.
3. **Canvas/text fidelity:** window graphics and outlined text must look like Chrome; differential
   tests catch drift (§8). Exact `measureText` widths drive line wrapping in message plugins.
4. **Upload bandwidth (MZ):** ~0.3–0.6 Mpx per frame re-uploaded on average in menus; measure on Piglet in
   Phase 1, then dirty-rectangle `texSubImage2D` where the source canvas tracks changed regions.
5. **Library version drift:** many PIXI versions (MV 1.0–1.6 ship PIXI 2.x/4.x; MZ 5.x), Effekseer
   versions across MZ releases. Test across MV/MZ versions (we still lack an MV ≤ 1.5 / PIXI 2.x game).
6. **Plugins needing more of Node** (`crypto`, `child_process`, `os` details) or DOM (HTML overlays,
   `<input>` for name entry plugins, `<iframe>`): logged with the plugin name; static scan of more
   games before the alpha.
7. **Memory:** every `Bitmap` = CPU canvas + GPU texture; decoded audio (§5.5). Track in the HUD.
8. **Load times:** PhysFS-like buffered reads (mkxp-z lesson: unbuffered reads cost 100–600 ms per
   SE), decoding on worker threads, bytecode cache.

## 8. Testing strategy

- **API unit tests** (Phase 2): `tests/api/*.js` run headless on the PC build, each printing
  `PASS/FAIL` with expected values (many generated from Chromium by the same test file).
- **Differential testing** (Phase 3): the tracer's driver runs a game in Chromium and in our PC build
  with the same scripted inputs and a fixed RNG seed/time base (`Math.random`, `performance.now`
  and `Date.now` made deterministic in both); screenshots at fixed frames + per-call text metric
  dumps (`measureText`, glyph runs) compared with a tolerance; reports list the first diverging frame.
- **Trace replay:** the API inventory keeps growing as new games are traced; every new API seen is a
  checklist item.
- **PS4 batches** only after a PC pass, with exact steps and what to look for; klog capturing.

## 9. Phase plan (from the brief, with the changes I'd make)

| phase | content | gate |
|---|---|---|
| 0 | inventory (done), game list (done), this design, repo name + licence | your go |
| 1 | QuickJS cross-compiled; JS benchmark PC vs PS4; load MV+MZ core + pixi.js with stub DOM; minimal WebGL1 binding drawing a PIXI sprite scene; frame time. **Added:** a "headless MV" run on PC (real game scripts, null GL) to get JS ms/frame per scene before touching the PS4, and an upload-bandwidth test on Piglet. | ≥30 fps realistic? else options (§7.1) |
| 2 | PC core runtime: event loop, DOM-lite, loading, NW.js shim, input, storage, unit tests | MV title screen on PC (2D canvas may be stubbed) |
| 3 | WebGL1 complete, Canvas 2D, fonts, Web Audio; differential testing | MV + MZ playable on PC → **Ultrareview checkpoint 1** |
| 4 | first MV game on PS4: boot → title → new game → map → battle → save/load; package, picker, menu, error screen, klog | your hardware test |
| 5 | MZ: Effekseer native, VorbisDecoder stub, FontFace, PIXI 5 specifics; first MZ game on PS4 | your hardware test |
| 6 | performance: bytecode cache, profiling on PS4 (JS vs GL vs Canvas), upload optimisation | targets met |
| 7 | test set, compatibility list, release checklist → **Ultrareview checkpoint 2** before release | alpha |

Changes compared with the brief's recommended architecture:
- **WebGL1 only, deliberately**, even though MZ prefers WebGL2 (Piglet is GLES2); confirmed MZ runs on WebGL1.
- **No IndexedDB**; MZ's localforage falls back to localStorage (to verify).
- **Library substitution** as a general mechanism (Effekseer, VorbisDecoder now; PIXI hot spots only
  if Phase 1 says so) instead of a Wasm interpreter.
- **pixman + FreeType** for Canvas 2D (not canvas_ity), see §4.
- Texture versioning for the Piglet upload hazard is designed in from the start.
- `process.platform` = `win32` (tentative: games and plugins are written and tested on Windows; revisit once more plugins are scanned).

## 10. Open questions for you

1. Repo name and licence (the runtime's own code; all dependencies are permissive).
2. An MV game made with MV ≤ 1.5 (PIXI 2.x) to add to the test set, when you find one.
