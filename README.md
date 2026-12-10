# mvmz-ps4

A runtime that plays **RPG Maker MV and MZ** games on jailbroken PlayStation 4 consoles (GoldHEN),
the way [mkxp-z-ps4](https://github.com/igi4474/mkxp-z-ps4) plays XP/VX/VX Ace games. The game's own
JavaScript (core scripts, plugins, its bundled pixi.js) runs on the QuickJS engine as shipped; this
project implements the browser and NW.js APIs underneath it (WebGL1 on the PS4's GLES2, Canvas 2D,
Web Audio, Gamepad API, NW.js `fs`/`path`/`process`), so saves stay compatible with the PC version.

**Status: early development (Phase 2, core runtime). Nothing playable yet.**

- `docs/DESIGN.md`: architecture, libraries, risks, phase plan.
- `docs/API-INVENTORY.md`: the browser/NW.js API surface real games use, measured with `tools/tracer`.
- `docs/STATUS.md`: current state (HANDOFF section on top); `docs/NOTES.md`: findings and fixes.

## Obfuscated plugins (string resolver)

Some commercial plugin sets (for example VisuStella MZ) are protected with the obfuscator.io
"string array" scheme: nearly every property name in the code goes through a small decoder function,
`this[_0x45ca(0x1f2)]` instead of `this.name`. That costs a function call and a slow computed-key
lookup per access. On the PS4 it is about half of the per-frame cost of such plugins: a VisuStella
sample map takes 80 ms per frame with it and 43 ms without it.

So when a script is loaded, mvmz-ps4 replaces those decoder calls with the strings they return,
**in memory only**:

- The plugin files on disk are never changed, and modified copies are never written anywhere. The
  only thing stored is the compiled bytecode cache in `/data/<app>/cache`, as for every script, and it
  never leaves the console.
- It works on the obfuscator.io pattern in general, not on one vendor's files. To find the strings it
  runs only the three small pieces that define them (string array, rotation, decoder), separately
  from the game, with time and memory limits.
- It is strict. The changed script is used only if the pattern matches exactly, every call decodes to
  a string and the result compiles. Otherwise the original file runs unchanged.
- It can be switched off per game in the in-game menu (default: on).

This is the same kind of change as editing a plugin for your own use on your own copy of the game.
For example, VisuStella's terms allow editing their plugins to suit your needs and forbid
redistributing them. mvmz-ps4 redistributes nothing: it never saves a modified plugin, and the game
files stay as you copied them.

## License

GPL-3.0-or-later (see `LICENSE`). Third-party components: `THIRD_PARTY_NOTICES.md`.
Not affiliated with Sony, Gotcha Gotcha Games, KADOKAWA or the RPG Maker brand. No Sony SDK files,
firmware modules or game data are part of this repository.
