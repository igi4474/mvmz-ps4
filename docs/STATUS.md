# STATUS

## HANDOFF (read first)

- **Phase:** 1 (feasibility spike), started 2026-12-09 after the user's go. Repo `mvmz-ps4`
  (private on GitHub once created; GPL-3.0-or-later). Not pushed yet: ask before the first push.
- **Phase 0 results:** `docs/API-INVENTORY.md` (measured), `docs/DESIGN.md`, `docs/NOTES.md`.
- **User decisions (2026-12-09):** GPL-3.0-or-later; reuse from mkxp-z / mkxp-z-ps4 / easyrpg-ps4
  allowed with the origin noted in the commit; `THIRD_PARTY_NOTICES.md` kept current; `Date.now()`
  = monotonic clock anchored to the real time once at startup; all builds use
  `-ffile-prefix-map=$HOME=/build`; the MV <= 1.5 (PIXI 2.x) gap is skipped for now.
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

- 2026-12-09: tracer built and self-tested; games approved and copied; fixed tracer/bot issues
  found by real games (CSS named properties hidden by the miss-proxy, MZ scene timing, pending
  choices, missing animation files, MV/MZ caught errors invisible, WSL clock steps freezing MV);
  WebGL2 disabled in traces (PS4 = WebGL1); inventory + design written.
