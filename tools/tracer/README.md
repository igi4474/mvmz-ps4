# API tracer (Phase 0)

Measures which browser / NW.js APIs RPG Maker MV/MZ games really use, so the PS4 runtime
implements exactly that. Runs a game in headless Chromium (Playwright), wraps every host
interface, plays it with a bot, and writes a checklist (`docs/API-INVENTORY.md`).

## Setup (no sudo)
- Node: `~/ps4/tools/node` (official linux-x64 tarball, SHA256 checked).
- `npm install` here, then `npx playwright install chromium`.
- Chromium's missing system libs (libnss3, libnspr4, libasound2t64) are unpacked from the
  Ubuntu .debs into `~/ps4/tools/chromium-libs` (`apt-get download` + `dpkg -x`).
- `. ./env.sh` puts both on PATH / LD_LIBRARY_PATH.

## Use
    . ./env.sh
    node run-game.mjs --game <game dir> --name <codename> --mode nwjs     # fake NW.js (what the PS4 runtime is)
    node run-game.mjs --game <game dir> --name <codename> --mode browser  # plain browser path
    node scan.mjs     --game <game dir> --name <codename>                 # static scan
    node report.mjs   [--games labels.json]                               # -> docs/API-INVENTORY.md
`run-game.mjs` options: `--minutes N` (bot phase budget, default 5), `--headed`, `--probe` (stop after the mouse phase, logging renderer state), `--webgl2`
(WebGL2 is **off** by default: the PS4 only offers WebGL1, and PIXI 5/Effekseer take a different
path when WebGL2 exists). `$MVMZ_WORK/out/run-all.sh` runs the whole set (local only).

Game copies and outputs live **outside the repo** in `$MVMZ_WORK` (default: `../mvmz-research`
next to the repo). Outputs go to `$MVMZ_WORK/out/<codename>-<mode>/` (trace.json, shaders.txt, console.log, driver.log,
shots/, fs-overlay/). `out/` is git-ignored: it holds game screenshots, saves and shaders.
The game folder is never written: the NW.js shim's writes land in `fs-overlay/`.

## How it works
- `inject/tracer.js` (init script, runs before any page script): wraps every method and
  accessor of every Web IDL interface prototype, static members, and the global object's own
  members; constructor globals become recording Proxies. Each record keeps argument
  signatures (types, WebGL enum names, selected string values such as fonts, composite ops,
  URL classes like `img/pictures/*.png`), the direct calling script and the first non-library
  script up the stack, and the game phase. Per-frame counters (GL calls, draws, texture
  uploads, 2D calls, XHRs) are kept per phase. Feature probes (lookups of absent properties)
  are caught by a Proxy at the end of each root prototype chain; Chrome's global chain is
  immutable, so probes on `window` itself come from the static scan instead. Interfaces with
  named/indexed getters (CSSStyleDeclaration, Storage, collections) are skipped: with a Proxy in
  their chain V8 hides their named properties (`style.fontFamily = x` became a JS expando and MV's
  GameFont never loaded). MV/MZ catch their own exceptions (error screen), so `console.error` with
  an Error is recorded as a page error too.
- `inject/nwjs-shim.js`: Linux-like NW.js (`require('fs'|'path'|'os'|'nw.gui'|...)`, `process`,
  `nw`, `global`, `Buffer`), every member access recorded; unknown modules are recorded and
  throw when used. fs goes over synchronous XHR to the driver.
- `inject/bot.js`: fake "standard" gamepad (headless Chromium has none) + game-state query.
- `run-game.mjs`: local HTTP server (with case-insensitive fallback, recorded), the fs
  endpoint, and the play script: title -> map (keyboard, gamepad) -> menus -> mouse ->
  screen effects/message/choice -> audio -> forced scenes -> save/load -> battle -> video ->
  F2/F3/F4 + resizes. Before any forced scene change it waits until the current scene has
  started (MZ builds Scene_Map's windows only after the map loads) and clears a pending
  message/choice; it only plays an animation whose image/effect files exist. A game that shows
  its error screen is logged as `GAME HALTED` in driver.log.
- `selftest-game/`: tiny synthetic page (our own code) used to test the tracer itself.
