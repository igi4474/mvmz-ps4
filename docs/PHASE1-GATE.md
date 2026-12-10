# Phase 1 gate report: is ≥30 fps realistic on PS4?

2026-12-10. Based on PS4 runs 1 and 2 (`spike_app`, title MVMZ00090), the PC headless runs and
the PC profiler. Logs and screenshots are outside the repo: `~/ps4/out/klog/`,
`~/ps4/out/mvmz-ps4-logs/` (run 2: `run2/spike-log.txt`, `run2/shots/`).

## Answer

- **MV: yes.** Game JS fits 60 fps on maps and in battle on average, with occasional spikes. The
  frame rate seen in run 2 is limited by two problems in our binding, and both have measured fixes
  (below). MV's PIXI 4 path still has three rendering bugs on the PS4 to fix.
- **MZ with a heavy plugin set (the VisuStella sample): no, not with the interpreter as it is.**
  The map costs 94 ms of JS per frame (~10 fps); 30 fps needs ~3x. The cost is spread across the
  whole engine (interpreter overhead), not in one function we could replace. Menus (26 ms) are
  close to 30 fps already; battle averages 66 ms.
- **Unknown: plain MZ** (MZ without big plugin packs). We have no measurement; it is cheap to get
  (see "Next measurements").

## What PS4 run 2 measured

| | run 1 | run 2 |
|---|---|---|
| Octane geometric mean (PC ~2100) | 244 | 240 |
| Rendered pass | died at once (Shacc rejects `sample`) | MZ: full scenario; MV: title, then a JS error |

Headless JS ms/frame on PS4, run 2 (mean / p99; the same as run 1 within ~5%):

| game | title | map | menu | battle |
|---|---|---|---|---|
| mv-yep (MV + 38 Yanfly) | 0.72 / 0.83 | **7.8 / 15.3** | 1.1 / 1.7 | 7.5 / 32.7 |
| mz-visu (MZ + VisuStella) | 4.8 / 5.1 | **94 / 181** | 26 / 52 | 66 / 250 |

Rendered pass on PS4 (JS + GL submission per frame, mean; then GPU and draw counts):

| scene | headless | rendered | GL calls / draws | GPU time (glFinish) |
|---|---|---|---|---|
| mv-yep title | 0.72 | 16.8 | 55 / 3 | 16.7 (includes a flip wait) |
| mz-visu title | 4.8 | 17.3 | 214 / 10 | 17.2 (includes a flip wait) |
| mz-visu map | 94 | 100 | 516 / 20 | 7.1 |
| mz-visu menu | 26 | 47 | 1096 / 57 | 9.1 |
| mz-visu battle | 66 | 82 | 740 / 38 | 10.9 |

- The GPU is not the limit: the MZ map at 1280x720 takes ~7 ms of GPU time.
- Screenshots: MZ title, map (ground tiles included, so the PC black-tile problem was llvmpipe only),
  battlers and the menu match the PC reference. Canvas-backed bitmaps (windows, text, battlebacks)
  are blank on both until Canvas 2D (Phase 3).

## Problems found in run 2 (all in our code or in PIXI 4 on Shacc, none blocking the gate)

1. **glFinish before the swap costs a whole extra vsync.** With zero draws, glFinish takes 16.7 ms
   and present 33.3 ms: Piglet's glFinish waits for the previous flip. The benchmark loop, which
   swaps without glFinish, holds 16.5 ms/frame. Fix: no glFinish in the frame path; GPU time from
   `GL_EXT_disjoint_timer_query` (the PS4 has it).
2. **`bufferSubData` into a buffer the GPU still uses stalls** until that frame is done: MV title
   0.72 ms of JS becomes 16.8 ms with 3 draws; MZ title 4.8 becomes 17.3. Benchmark, 60 batches x
   30 quads: subdata into the same buffer 204 ms/frame, `bufferData` (orphan) 0.45 ms, ring buffer
   0.31 ms. Fix: the binding turns PIXI's `bufferSubData` calls into orphan/ring writes.
3. **MV (PIXI 4.5.4) on Shacc:**
   - Filter crash in `syncUniforms` (`pixi.js:19031`): a `float` uniform PIXI declared is not in the
     program's active uniforms on Shacc (on Mesa it is). Likely `ColorMatrixFilter`/`ToneFilter`
     (`uniform float m[20]`, `uAlpha`). MV's SceneManager stops on the error, so the MV map phase
     ran with 0 draws and the menu never opened. Needs a PS4 run that logs `getActiveUniform` per
     program.
   - The title screen is black after the first frame (boot frame correct; PC correct).
   - Character sprites on the first map frame are garbled (thin slices), tiles are correct.
     Suspects: PIXI 4's multi-texture batch shader with 16 units on Shacc, or the stall path of (2).
   - PIXI 5 (MZ) has none of these.
4. **`error.stack` has no message line** in QuickJS (known since Phase 1 headless): the MV error's
   text was lost in both klog and the file log. Fix in Phase 2: a V8-style `stack` with the
   `TypeError: message` header.
5. **Hitches:** shader compile+link 87-255 ms per program on Shacc (MZ menu open: 228 ms inside GL
   in one frame). Fix: program binary cache (`GL_SCE_piglet_shader_binary` is present).
6. The raw-shader probe in the headless pass (`glprobe_check_program`) compiles PIXI's sources
   without the binding's renames, so its 6 `sample` failures are expected; it now only counts
   compile cost.

## Where MZ's map time goes (PC profiler, shares only)

- Game update (`SceneManager.updateMain`) ~77%, PIXI render (`Renderer.render`) ~23%.
- In the update: sprite updates (`Spriteset_Map.update`, mostly `Sprite_Character.update` for 34
  events and 100 `Sprite_Picture`s) ~55%, game logic (`Game_Map.update`) ~13%.
- The largest single self time is VisuStella's `Game_System.getEventIconData` at ~6%; PIXI
  `updateTransform` + `calculateBounds` together are large but recursive (inclusive times overlap).
- So no single function is worth more than a few percent: the gap is general interpreter speed.

## Options for MZ (DESIGN §7.1), with what each can give

| option | expected gain on the MZ map | cost | note |
|---|---|---|---|
| (a) runtime/engine tuning: `-O3`, LTO, PGO on game traces, GC thresholds, host property access | 1.2-1.5x (estimate) | days | worth doing anyway; not enough alone |
| (b) native fast paths for PIXI 5 transform/bounds/batching | maybe 1.3x on this game (estimate) | weeks | helps every MZ game; plugin code stays interpreted |
| (c) render at 30 fps, logic at 60 | none: render is only ~23% | small | rendering at 30 skips draws, not updates |
| (c') logic at 30 updates/s | 2x | small | changes game timing (animations, movement); only as an opt-in per game |
| (d) a JIT | ~5-10x (estimate: JIT vs interpreter) | large: an engine port | needs executable memory for homebrew; untested |

None of (a)-(c) closes a 3x gap alone; (a)+(b) together might reach ~2x. Getting 30 fps for
plugin-heavy MZ games realistically needs (d) or games lighter than the VisuStella sample.

## Recommendation

1. **Go to Phase 2**, with MV as the first target. The PC core runtime (event loop, DOM-lite,
   loading, NW.js shim, input, storage) is needed whatever MZ's answer turns out to be. Fold the
   binding fixes 1, 2 and 4 above into Phase 2 and debug the PIXI 4 Shacc bugs (3) with a small PS4
   test run.
2. **Before deciding on MZ, three cheap measurements** (about a day of work, one PS4 run):
   - plain MZ: the MZ 1.9 engine with mz-visu's data and no plugins (built like mv-yep), headless on
     PC and PS4: does MZ itself fit, or only VisuStella not?
   - engine build tuning (a) on Octane and the headless games: what -O3/LTO/PGO give on the PS4.
   - JIT feasibility on PS4 homebrew: can our app map memory as executable (the kernel's JIT
     shared-memory calls) with the authinfo we sign with? A yes makes (d) a real option; a no rules
     it out.
3. Then decide: MZ fully supported, MZ supported with a "heavy plugins may run slowly" note, or
   MZ deferred.
