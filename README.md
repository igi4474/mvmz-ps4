# mvmz-ps4

Plays **RPG Maker MV and MZ** games on jailbroken PlayStation 4 consoles (GoldHEN), the way
[mkxp-z-ps4](https://github.com/igi4474/mkxp-z-ps4) plays XP/VX/VX Ace games. The game's own
JavaScript (core scripts, plugins, its pixi.js) runs unchanged; mvmz-ps4 provides what a browser
and NW.js would give it (WebGL, Canvas 2D, Web Audio, gamepads, files), so saves stay compatible
with the PC version.

**Version 0.1.0-alpha.** An early test release: tested with a handful of games. Expect problems,
and please report them with `/data/mvmz-ps4/log.txt` attached.

## You need

- A PS4 with GoldHEN, and a way to copy files to it (FTP or USB).
- **Shader compiler modules** `libScePigletv2VSH.sprx` and `libSceShaccVSH.sprx` in
  `/data/mvmz-ps4/modules/`. RPG Maker games compile their WebGL shaders while they run, which the
  PS4's standard graphics driver can't do without them. These are Sony files: **not included, and
  you have to supply them yourself.** If mkxp-z-ps4 already has them in `/data/mkxp-z/modules/`,
  mvmz-ps4 uses those.
- An RPG Maker MV (1.6 or later) or MZ game as a **DRM-free PC copy** (see below).

## Install

1. Download `mvmz-ps4-v0.1.0-alpha.pkg` from the release.
2. Install it with GoldHEN's Package Installer (for example from `/data/pkg` or a USB drive).
3. Put the two shader compiler modules in `/data/mvmz-ps4/modules/` (not needed if mkxp-z-ps4
   already has them).
4. Start mvmz-ps4 once. It creates `/data/mvmz-ps4/games/`.

## Add games

Copy each game's folder (the PC version: the folder with `index.html`, or with `www/index.html`)
to `/data/mvmz-ps4/games/<any name>/`. Games encrypted with RPG Maker's own asset encryption work as
they are. In the game list, Triangle looks for new games.

## Controls

**Game list:** Left/Right choose a game, Cross starts it, Up/Down reach its settings, Triangle
refreshes, Circle quits.

**In a game:** the game's own controls. D-pad or left stick moves, Cross is OK, Circle cancels,
Square is shift (dash), Triangle opens the game's menu, L1/R1 page. Games made for the Japanese
layout: set **Confirm button** to Circle (swaps Cross and Circle).

**Touchpad click** (or L3 + R3) pauses the game and opens the mvmz-ps4 menu: FPS limit, what to do
when the game falls behind, volume, screen scaling, FPS counter, confirm button, JS engine, JIT
check, quit to the game list, quit.

## The two JavaScript engines

mvmz-ps4 carries two engines:

- **JavaScriptCore** with its JIT compiler: fast. Plugin-heavy MZ games run about three times
  faster than on QuickJS (the VisuStella MZ sample: ~57 fps on the map instead of ~20).
- **QuickJS**: an interpreter that works everywhere.

At start-up mvmz-ps4 checks whether the system lets it run JIT code (some jailbreaks refuse
executable memory). If it can, games run on JavaScriptCore; if not, they run on QuickJS
automatically, and `log.txt` says which engine ran and why. JavaScriptCore never runs without
its JIT: it would be slower than QuickJS.

- **JS engine** (in-game menu, saved per game): Auto (the default), QuickJS or JavaScriptCore.
  It applies the next time the game starts. JavaScriptCore still needs the JIT check to pass.
- **JIT check** (in-game menu): Passed or Failed. If the check ever made the app stop at
  start-up, it counts as failed from then on; Cross on **JIT check** clears that, and the check
  runs again at the next start (Quit to game list restarts the app).

## Saves and files

- MV and MZ save in the game's own `save` folder (`/data/mvmz-ps4/games/<game>/save` or
  `.../www/save`): the same files as on PC, so saves can be copied both ways.
- Games that save under their Windows user folder (`%APPDATA%` and the like) save in
  `/data/mvmz-ps4/user/<game>/`, which is the game's drive `C:`.
- mvmz-ps4 writes only inside `/data/mvmz-ps4/`: settings (`settings.ini`, `settings/<game>.ini`),
  the log (`log.txt`) and the files above.

## DRM-free copies only

mvmz-ps4 runs games you own as DRM-free copies. It does not bypass DRM: a game that checks for
Steam (through the greenworks add-on) is told that Steam is not running, as on a PC without Steam,
and stops at its own check. That is by design. Steam features such as achievements are off in
every game.

## Known limits of this alpha

- **Movies are skipped**: the "Play Movie" command continues at once (planned).
- MV 1.5 and older (pixi.js 2) is not supported.
- Native add-ons (`.node` files) cannot load. WebAssembly exists only on JavaScriptCore and is
  untested on the console.
- OfflineAudioContext and oscillator sounds are silent (rarely used).
- Without the JIT (QuickJS), plugin-heavy MZ games are slow.
- Map and scene changes can pause briefly while they load.
- Very large games are untested and may run out of memory (the app has about 1.6 GB plus graphics
  memory).

## Obfuscated plugins (string resolver)

Some commercial plugin sets (for example VisuStella MZ) are protected with the obfuscator.io
"string array" scheme: nearly every property name in the code goes through a small decoder
function, `this[_0x45ca(0x1f2)]` instead of `this.name`. On the PS4 that is about half of the
per-frame cost of such plugins (a VisuStella sample map: 80 ms per frame with it, 43 ms without).

So when a script is loaded, mvmz-ps4 replaces those decoder calls with the strings they return,
**in memory only**:

- The result is **never written to disk**: the plugin files stay exactly as you copied them, and
  no modified copy (or compiled form of one) is stored anywhere.
- It works on the obfuscator.io pattern in general, not on one vendor's files. To find the strings
  it runs only the three small pieces that define them (string array, rotation, decoder),
  separately from the game, with time and memory limits.
- It is strict: the changed script is used only if the pattern matches exactly, every call decodes
  to a string and the result compiles. Otherwise the original file runs unchanged.
- It can be switched off per game: `string_resolver=off` in `/data/mvmz-ps4/settings/<game>.ini`
  (default: on).

This is the same kind of change as editing a plugin for your own use on your own copy of the game.
VisuStella's terms, for example, allow editing their plugins to suit your needs and forbid
redistributing them; mvmz-ps4 redistributes nothing.

## For developers

- `docs/DESIGN.md`: architecture, libraries, risks. `docs/STATUS.md`: current state (start at the
  newest HANDOFF). `docs/NOTES.md`, `docs/JSC-STUDY.md`: findings and measurements.
- `docs/RELEASE.md`: how a release is built, scanned and published with its complete source.

## License

GPL-3.0-or-later (see `LICENSE`). Third-party components and their licences:
`THIRD_PARTY_NOTICES.md`. Each release comes with an archive of its complete corresponding source.
Not affiliated with Sony, Gotcha Gotcha Games, KADOKAWA or the RPG Maker brand. No Sony SDK files,
firmware modules or game data are part of this repository.
