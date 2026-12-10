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

## Follow-up: the three MZ measurements (Phase 2, PS4 run 3, 2026-12-10)

Run 3 = Phase 2 binding fixes + QuickJS built with -O3 + LTO + PGO. Logs:
`~/ps4/out/mvmz-ps4-logs/run3/` (`run3.txt` = this run's part of `spike-log.txt`, `shots/`).

**1. Plain MZ** (`mz-plain`: mz-visu's MZ 1.9 engine, data and art, no plugins; two VisuStella
move-route scripts blanked). Headless JS ms/frame, mean / p99:

| game | title | map | menu | battle |
|---|---|---|---|---|
| mz-plain, PS4 | 2.7 / 3.4 | **12.4 / 50** | 8.9 / 15 | 15.7 / 26 |
| mz-visu, PS4 | 4.6 / 5.2 | 80 / 156 | 23 / 47 | 56 / 196 |
| mv-yep, PS4 | 0.75 / 1.0 | 8.0 / 16 | 1.1 / 1.7 | 7.6 / 31 |
| mz-plain, PC | 0.32 / 0.54 | 1.5 / 5.8 | 1.2 / 1.9 | 1.9 / 3.2 |

Plain MZ fits 30 fps with room to spare and is close to 60 on maps (the p99 of 50 ms is a few
frames, to look at in Phase 6). So: **MZ is supportable; heavy plugin sets are what is slow**
(per the user's rule: MZ supported with a "heavy plugin games may be slow" note).

**2. QuickJS build flags** (clang 18, `scripts/qjs-variants.sh`; PGO trained on Octane + mz-visu):

| variant | Octane PC | mz-visu map PC | mz-plain map PC | mv-yep map PC |
|---|---|---|---|---|
| -O2 | 2060 | 8.68 | 1.50 | 1.03 |
| -O3 | 2029 | 8.44 | 1.50 | 1.03 |
| -O2 + LTO | 2045 | 8.42 | 1.52 | 1.02 |
| -O2 + PGO | 1980 | 9.13 | 1.60 | 1.07 |
| -O3 + LTO + PGO | 1963 | 8.82 | 1.63 | 1.06 |

On PC all within noise (±3%); PGO slightly worse although the profile covers the interpreter.
On PS4, -O3 + LTO + PGO vs run 2's -O2: Octane 246 vs 240 (+2.6%), mz-visu map 80 vs 94 ms
(-15%, the PGO training workload), mv-yep map 8.0 vs 7.8 (+3%, not trained). Only the trained
game gained. Not worth the build complexity now; revisit with a broad training set in Phase 6.

**3. Executable memory on PS4 (GoldHEN):** anonymous `mmap` RWX works, RW then `mprotect` RX works
(0.008 ms), both executed test code (returned 42). `sceKernelJitCreateSharedMemory` is refused
(0x80020001), not needed. So a JIT is not blocked by the system. No JIT work without the user.

**MV on PS4 now runs the whole rendered scenario**, screenshots match PC (title image, map
sprites, MZ battle hue filter too). The uniform table never differed from Shacc's own list, and
the uniform-array probe passes on Shacc, so the run 2 bugs were not uniform reporting. The change
that remains is the bufferSubData re-allocation: Piglet apparently gives wrong vertex data (not
just a wait) when an in-use buffer is written. To confirm with an `MVMZ_BUFSUB=plain` pass.

**Still 30 fps when rendered:** MV title, 0.75 ms of JS, takes 16.5 ms for JS + GL submission and
16.8 ms in the swap: FRAME 33.3 ms. Likely the game's first draw into the canvas FBO waits for the
previous frame's blit (which reads that texture and runs only at vsync). Fix: two canvas colour
textures used in turn. The GPU timer row includes the swap wait (query placement), to fix too.
Two GL errors (INVALID_OPERATION, INVALID_VALUE) during MZ's boot canvas set-up, PS4 only.

## Run 4 (2026-12-10 evening): Bellard's QuickJS, string resolver, real-play estimate

Logs: `~/ps4/out/mvmz-ps4-logs/run4/` (`run4.txt`, `shots/`). Build: Bellard QuickJS 2026-06-04,
-O2, no LTO/PGO; canvas buffer ring; GPU timer without the swap. 0 failures.

**Engine.** Bellard vs quickjs-ng, same -O2 (run 2): Octane 277 vs 240 (+15%), headless map mv-yep
6.57 vs 7.77 ms, mz-visu 77.5 vs 94 ms (-18%), mz-plain 10.25 ms (ng+PGO run 3: 12.4). Now the default.

**String resolver** (`mz-visu-deob` = mz-visu with the decoder calls resolved; the runtime now does
this in memory, `src/js/strres.c`). PS4 headless with Bellard, ms per frame (one update per frame):

| mz-visu | map | one map update | battle | one battle update | menu |
|---|---|---|---|---|---|
| as shipped | 77.5 | 64.0 | 56 (ng) | 40.5 (ng) | 23 |
| resolved | **36.0** | **24.5** | **27.4** | **15.5** | 14.6 |

**Real-play estimate for mz-visu (resolver + Bellard).** In real play MZ runs
`round(smoothed frame time / 16.7 ms)` updates per rendered frame, at most 2, so any frame slower
than ~25 ms costs 2 updates + 1 render, and the frame ends on a vsync. Measured on the PS4 (rendered
pass, one update per frame): map update U = 25.1 ms, render R = 18.0 ms (JS + GL), present P = 8.6 ms;
battle U = 15.6, R = 25.4, P = 13.7 (battle varies a lot: p90 frame 67 ms).

| | frame with 2 updates | on vsync | fps | game speed |
|---|---|---|---|---|
| map, binding as now | 2x25.1 + 18.0 + 8.6 = 77 ms | 83 ms | 12 | **40%** of real time |
| map, vsync stall fixed (R ~12, P ~2) | 64 ms | 67 ms | 15 | **50%** |
| battle, binding as now | 2x15.6 + 25.4 + 13.7 = 70 ms | 83 ms | 12 | **40%** |
| battle, vsync stall fixed | 45 ms | 50 ms | 20 | **67%** (heavy turns less) |
| map without the resolver (Bellard) | 2x64 + ~20 + ~9 = 157 ms | 167 ms | 6 | 20% |

So for this plugin set the resolver doubles real-play speed, but maps still run at about half speed,
and battles at 40-67%: "heavy plugin games may be slow" means visibly slow motion for VisuStella-heavy
MZ games. Plain MZ (mz-plain: map update 4.0 ms, render ~8 ms without the stall) runs at full speed
and could reach 60 fps once the stall is gone.

**Rendering findings.**
- The 33.3 ms frame (2 vsyncs) remains with the canvas buffer ring: on MV's title, 0.07 ms of game
  update and 0.08 ms in the timed GL calls, but 16.3 ms in "render", then 16.8 ms in the swap. An
  untimed GL call blocks for one vsync inside the frame. GPU time (query now without the swap) still
  reads ~16.8 ms, i.e. the GPU is paced by the flip, not busy. Next: name the blocking call (log any
  binding call over 2 ms) and a pass with swap interval 0.
- `MVMZ_BUFSUB=plain` (bufferSubData passed through): MV renders correctly and as fast as with the
  re-allocation. So the re-allocation is not what fixed run 2's MV bugs; they disappeared between run
  2 and run 3 (changes then: uniform table and `name[0]` location retry, glFinish removed, present
  order, error checks). Not isolated; MV is correct on the PS4 in runs 3 and 4. The re-allocation stays
  (the run 2 benchmark showed a 204 ms stall for heavy bufferSubData streaming).
- The two GL errors (0x0502, 0x0501) appear in every MZ boot and once in MV's second pass, after
  the plugin scripts load. The GL-debug pass (checks after draws and uniform calls) did not catch them,
  so they come from another call. Next: check after every call.

## Run 5 (2026-12-10 night): the 33 ms frame explained

Logs: klog only (`~/ps4/out/klog/mvmz-spike-run4-20261210.log`, last run). 0 failures, 1415 s.

- **`gl.flush()` waits on Piglet.** With every binding call timed (`MVMZ_GL_TRACE=4`), the only
  call over 4 ms during play is `flush()`: about 12 ms on every MV frame (538 times), plus shader
  compiles at load (50–210 ms each). MV's `Graphics.render` and PIXI call `gl.flush()` after each
  render. In Chrome that returns at once; on Piglet it waits for the GPU, which waits for the
  flip. With swap interval 0 the frame stays at 33.3 ms, so the swap itself still waits for vsync
  (as it should); the extra vsync was the flush. Fix: WebGL `flush()` is a no-op (our present
  flushes); `MVMZ_GL_FLUSH=1` restores it for comparison. Run 6 checks that frames drop to 16.7 ms.
- **The two start-up GL errors** (0x0501, 0x0502) are pending before the new context's first call
  (`isContextLost` in PIXI 4, `getContextAttributes` in PIXI 5), and the context constructor makes
  no GL calls. In run 4 they appeared only in passes that followed another game in the same
  process, so the previous game's teardown leaves them. The runtime runs one game per process, so
  this matters only for the spike; `mvmz_webgl_init` now logs errors pending at init (run 6).
- Execmem as before: RWX yes, RW->RX yes, Sony JIT shared memory no.

## Run 6 (2026-12-10 night): flush() no-op, 60 fps

0 failures, 1110 s. Rendered, mean frame time in ms (1/60 s = 16.7):

| game | title | map | menu | battle |
|---|---|---|---|---|
| mv-yep | 16.6 | 16.8 | 16.6 | 17.1 |
| mv-yep, real `glFlush` (diagnostic) | 33.3 | 33.5 | 33.3 | 33.8 |
| mz-plain | 17.3 | 17.7 | 17.6 | 24.7 |
| mz-visu (resolver in memory) | 17.0 | 44.4 | 35.4 | 42.8 |
| mz-visu-deob (pre-resolved copy) | 17.0 | 44.2 | 35.5 | 42.0 |

- The flush no-op removes the extra vsync: MV holds 60 fps in every scene; plain MZ 60 fps
  except battle (~40 fps, one update 6.8 ms + render 17 ms).
- The in-memory resolver gives the same numbers as the pre-resolved copy (map update 25.7 ms).
- mz-visu's limit is now JS: map update 25.7 ms + render 18 ms; the MZ "render" share (PIXI 5
  scene walk in JS, 18–31 ms) is the next target (Phase 6).
- Correction to run 5: the MZ GL errors 0x0501/0x0502 are not left over from an earlier game
  (nothing is pending at init); they happen during MZ frames. Still unnamed; the trace pass
  checked only calls through the binding, so the source is outside it (present/blit path).
