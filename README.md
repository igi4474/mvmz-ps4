# mvmz-ps4

A runtime that plays **RPG Maker MV and MZ** games on jailbroken PlayStation 4 consoles (GoldHEN),
the way [mkxp-z-ps4](https://github.com/igi4474/mkxp-z-ps4) plays XP/VX/VX Ace games. The game's own
JavaScript (core scripts, plugins, its bundled pixi.js) runs unmodified on the QuickJS engine; this
project implements the browser and NW.js APIs underneath it (WebGL1 on the PS4's GLES2, Canvas 2D,
Web Audio, Gamepad API, NW.js `fs`/`path`/`process`), so saves stay compatible with the PC version.

**Status: early development (Phase 1, feasibility). Nothing playable yet.**

- `docs/DESIGN.md`: architecture, libraries, risks, phase plan.
- `docs/API-INVENTORY.md`: the browser/NW.js API surface real games use, measured with `tools/tracer`.
- `docs/STATUS.md`: current state (HANDOFF section on top); `docs/NOTES.md`: findings and fixes.

## License

GPL-3.0-or-later (see `LICENSE`). Third-party components: `THIRD_PARTY_NOTICES.md`.
Not affiliated with Sony, Gotcha Gotcha Games, KADOKAWA or the RPG Maker brand. No Sony SDK files,
firmware modules or game data are part of this repository.
