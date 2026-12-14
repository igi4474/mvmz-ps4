# Feasibility study: JavaScriptCore with JIT on the PS4 (no code)

Status: study written 2026-12-12 (item 2b); the user approved a trial the same day, structured
in §11 with its go/no-go criteria. Estimates are marked as estimates; facts measured in this
project carry their source.

## 1. Why JSC, and what it would buy

- Measured on PC (NOTES "Engine comparison", mz-visu, same frames): JSC with its JIT tiers is
  **3.7x (map) and 1.7x (battle)** faster than our QuickJS on update + render JS; V8 is 2.5x /
  2.1x. JSC's interpreter alone (LLInt, `JSC_useJIT=0`) is **1.5x slower** than QuickJS.
- So the whole gain depends on the JIT tiers running on the console. Without them JSC is worse
  than what we have.
- The 30 fps target for mz-visu needs ~2x overall (user's figures: ~2x26 ms update + 18 ms
  render today vs. 33 ms). JSC's PC gain covers that **if** the PS4 gains as much as the PC
  (item 2c measures this with `launch.txt jit-bench`).

## 2. Toolchain: Sony SDK vs OpenOrbis

- **The upstream PlayStation port** (Sony, in WebKit since 2018-2019: `PlatformPlayStation.cmake`,
  JSC first, later WebKit) builds with Sony's official SDK and Sony's libraries. We do not have the SDK,
  and could not ship anything built with it under GPL-3.0. Its sources are still a useful
  reference for what JSC needs on this OS (thread, memory and time APIs).
- **The OpenOrbis route: the JSCOnly port** (CMake `-DPORT=JSCOnly`, "dependency-free except
  ICU"; build-time tools perl, python, ruby, bison/flex on the host). Cross-compile it with the
  PacBrew/OpenOrbis clang 18 we already use. Needs from the target:
  - C++20 and libc++: the toolchain has libc++ (mkxp-z-ps4 and easyrpg-ps4 are C++). Its version
    has to be checked against what the chosen WebKit release requires. **Risk: medium.**
  - pthreads, TLS, `mmap`/`madvise`/`mprotect`: present (our runtime and workers use them).
  - **GC thread suspension:** JSC's conservative GC suspends mutator threads with signals on POSIX
    (`pthread_kill`, plus a handler that saves registers). Whether the PS4 kernel delivers
    signals to a chosen thread in a homebrew process is untested. **Risk: high**. A one-day
    probe settles it, the same way the execmem probe did.
  - WTF's `OS(UNIX)` / FreeBSD code paths exist (WebKitGTK builds on FreeBSD). Expect a few dozen
    `#if` changes where the PS4 libc lacks something (`/proc`, `sysconf` values, `getrlimit`).

## 3. Executable memory

- **Proven** (PS4 run 3, PHASE1-GATE.md): anonymous RWX `mmap` works, RW→RX `mprotect` works
  (0.008 ms), and test code executed. Sony's `sceKernelJitCreateSharedMemory` is refused and not
  needed.
- JSC's `ExecutableAllocator` on Linux reserves one large region up front for JIT code (on x86-64
  the default reservation is hundreds of MB to 1 GB of address space) and can run it RWX.
  To check: how much RWX address space the PS4 lets one process reserve. JSC's reservation size is
  a runtime option, so 64-128 MB is plenty for a game. **Risk: low-medium.**

## 4. ICU

- JSC needs ICU even with `Intl` off: string case mapping, normalisation, `localeCompare`
  (collation), and number/date formatting. MV/MZ use `toLocaleString` (18k calls) and
  `localeCompare` (DESIGN §2).
- Plan: cross-build ICU 7x (C/C++, a well-trodden cross-compile) with filtered data: English plus
  the CJK collation the test games need, roughly 3-6 MB instead of ~30 MB. **Estimate: 2-4 days.**
  Licence: Unicode-3.0 (permissive).

## 5. Moving our bindings

- Size of the job, measured: the native layer calls the QuickJS API **~1,190 times** through
  **92 distinct functions**. By folder: WebGL 383, js/runtime 291, audio 164, Canvas 2D 141,
  NW.js shim 128, host 40, media 26, net 21. About 3,100 lines of our JS (DOM-lite, NW.js shim)
  are engine-neutral and stay as they are.
- Two ways to bind:
  1. **JSC's public C API** (`JSContextRef`, `JSObjectRef`, `JSValueRef`: functions with callbacks,
     classes with private data, typed arrays without a copy via
     `JSObjectMakeTypedArrayWithBytesNoCopy` / `JSObjectGetTypedArrayBytesPtr`). It is stable and
     maps nearly one to one onto what we use. Per-call overhead is higher than the internal C++
     API, and WebGL makes thousands of host calls per frame. That cost has to be measured early,
     because host calls are where a JIT gains least (on PC the JS-to-WebGL boundary already
     dominates MZ's render JS).
  2. **The internal C++ API** (JSC `NativeFunction`s, custom `JSCell` classes, possibly DOMJIT for
     hot WebGL calls): fastest, but tied to JSC internals that change every release. Much more work.
- Recommended structure: one engine header (`mvmz_js.h`) covering the 92 functions, implemented
  once for QuickJS (today's code moves behind it unchanged) and once for JSC's C API. The
  bindings are converted mechanically to it. That also gives the fallback below.
- What our QuickJS patches do, and the JSC equivalent:
  - `Date.now` hook (monotonic clock anchored once): small patch to WTF's `WallTime`.
  - Legacy `RegExp.$1-$9`: JSC has them natively.
  - `error.stack` header line: JSC's stack format (`fn@url:line:col`) differs from V8's and from
    ours. Check the plugins that parse stacks again.
  - Interrupt counter (profiler): JSC has a watchdog and terminate API, and its own sampling
    profiler (`SamplingProfiler`, used by Web Inspector).
  - Bytecode cache for start-up: JSC has a code cache, but only through its C++ API. Start-up
    may get slower before that work is done.
- The obfuscator string resolver (`src/js/strres.c`) runs in its own small QuickJS sandbox and
  can stay on QuickJS.

## 6. QuickJS as the fallback

- Keep both engines behind `mvmz_js.h` and choose **at run time**: JSC when executable memory and
  the GC signal mechanism work (both probe-able at start-up), else QuickJS. With LLInt only,
  JSC is slower than QuickJS (measured), so falling back to QuickJS beats falling back to LLInt.
- Cost: the eboot grows by JSC + ICU (estimate 20-35 MB static, x86-64, all JIT tiers). QuickJS
  itself is ~1 MB.
- A per-game menu switch "JS engine: auto / QuickJS" fits the existing settings, for games
  that hit a JSC difference.

## 7. Memory

Estimates to verify on the console:
- Code: JSC + ICU data, 25-40 MB mapped.
- JIT code: tens of MB for an MZ game with VisuStella (bounded by the reservation, §3).
- Heap: JSC's tracing GC keeps more headroom than QuickJS's reference counting, typically 1.5-2x
  the live data between collections. Today's MZ games stay well inside the memory a GoldHEN
  homebrew process gets (STATS/`memoryUsage` measure this, with the exact figure from a console
  run), so this is not expected to be the limit. GC pauses are the bigger question: JSC's
  collector is concurrent and generational, which should help the scene-change hitches.

## 8. Effort estimate (estimates, agent sessions at the current pace)

| step | weeks | gate |
|---|---|---|
| 1. Probes on the console: signals to a chosen thread, large RWX reservation | 0.2 | both work, or stop here |
| 2. JSCOnly + ICU cross-built; `jsc` shell runs on the console, JIT tiers on | 2-3 | Octane and a headless mz-visu update loop on the console with JIT, against QuickJS: **decision point** |
| 3. `mvmz_js.h`; QuickJS behind it (no behaviour change, ctest green) | 1 | |
| 4. JSC implementation of `mvmz_js.h`; bindings converted; Date/error/interrupt equivalents | 2-3 | all five test games on PC with JSC |
| 5. PS4 integration, run-time engine choice, memory/GC tuning, host-call overhead | 1-2 | mz-visu at 30 fps on the console |

Total **~7-10 weeks**, with the go/no-go after step 2 (~3 weeks in). That gate measures the one
number that matters (PS4 update time with JIT) before any binding work. It also tells whether
item 2c's microbenchmark predicted the gain correctly.

## 9. Licences

JavaScriptCore: LGPL-2.1-or-later (some files BSD-2-Clause); WTF/bmalloc: BSD-2-Clause;
ICU: Unicode-3.0. All compatible with GPL-3.0-or-later; `THIRD_PARTY_NOTICES.md` would list them.

## 10. Biggest risks, in order

1. The PS4's gain from a JIT is smaller than the PC's (2c answers this cheaply).
2. GC thread suspension (signals) on the PS4 kernel (probe, §2).
3. Host-call overhead of the C API eats the gain in render-heavy frames (measure in step 2/4).
4. libc++/libc gaps in the OpenOrbis toolchain for a current WebKit release (pin a release; patch).
5. Maintenance: WebKit moves fast; pin one release tag and update deliberately.

Sources: [PlayStation port intent (webkit-dev, 2018)](https://lists.webkit.org/pipermail/webkit-dev/2018-October/030226.html),
[Enable building for PlayStation up through JavaScriptCore](https://bugs.webkit.org/show_bug.cgi?id=191072),
[PlatformPlayStation.cmake](https://webkit.googlesource.com/WebKit/+/d823d9e2eb98aad7803c654f520a4162552a5d26/Source/JavaScriptCore/PlatformPlayStation.cmake),
[JSCOnly port (trac)](https://trac.webkit.org/wiki/JSCOnly),
[JSCOnly becomes dependency-free except for ICU](https://lists.webkit.org/pipermail/webkit-dev/2016-April/028187.html).

## 11. Trial plan and go/no-go criteria (user decision, 2026-12-12)

The trial proves the speed before any binding work.

**Milestone 1, JS only.** JavaScriptCore with its JIT, cross-built for the PS4 with the OpenOrbis
toolchain, runs `tools/bench/mz-bench.js` headless: no WebGL or Canvas 2D bindings, stubs only
(as `spike/headless` does for QuickJS). It measures mz-visu map and battle JS (update and render
JS, same scenario and checksums as the engine table) on the console, against QuickJS running the
same headless setup. Our bindings are not touched until this number is in.

**Go/no-go criteria**, all four must hold:

| | criterion | how it is measured |
|---|---|---|
| a | The JIT runs on the console under GoldHEN | JSC's JIT tiers report compiled code (Baseline, DFG) during the bench run; not only the interpreter (LLInt) |
| b | Map and battle JS each at least **1.6x** faster than QuickJS on the PS4, so the battle frame lands under ~30 ms with margin | mz-bench headless on the console, both engines, same frames, battle checksums equal |
| c | No JIT compile stall over ~**100 ms** during play | longest frame in the measured phases (after the bench's warm-up), compile work on the game thread |
| d | Memory, with a trimmed ICU, fits next to the game with room to spare | process memory on the console during the bench: code + ICU data + JIT code + heap |

**Stop rule.** If any criterion fails at the 3-week mark, the trial stops: QuickJS stays the
engine, and the release scope becomes MV plus lighter MZ games.

**Constraints.**
- Nothing from Sony's SDK or devkit; OpenOrbis toolchain only. No firmware details in the repo.
- QuickJS remains a build option and the fallback. When bindings move (only after a "go"), they
  go behind an engine layer (`mvmz_js.h`, §5) instead of being rewritten in place.
- Licences of JSC, WTF/bmalloc and ICU are checked against GPL-3.0-or-later from the pinned
  release's own licence files and listed in `THIRD_PARTY_NOTICES.md`.
- Order: the console results of run 12 (late-swap, GC policy, cursor-sound clipping) come first.

## 12. Milestone 1 results on the console (2026-12-12)

JavaScriptCore (webkitgtk-2.54.4, JSCOnly, all JIT tiers, our ICU 78.3 trimmed to root/en/ja)
runs on the PS4 under GoldHEN, cross-built with the OpenOrbis toolchain and our libc++ 18. The
first console run crashed at JSC start-up (an abort; the build assumed 4 KB pages, the console has
16 KB); with 16 KB pages and smaller heap/JIT reservations (`patches/webkit-06`, a 64 MB JIT
reservation) it runs the whole bench. Trial app: `spike/jsc/jsc_trial.c`, pkg flavour `jsc`.

mz-visu, `tools/bench/mz-bench.js` headless (null WebGL, stub canvas), both engines in one app
launch, two rounds each (JSC first in this build). Milliseconds of JS per frame:

| phase | | QuickJS p50 / mean / p90 | JSC p50 / mean / p90 | speed-up (p50 / mean) |
|---|---|---|---|---|
| map | update | 25.2 / 26.9 / 28.8 | 5.6 / 6.8 / 6.6 | 4.5x / 4.0x |
| map | render JS | 10.4 / 16.3 / 50.4 | 2.1 / 2.5 / 4.1 | 5.0x / 6.5x |
| battle | update | 11.3 / 14.8 / 26.7 | 4.5 / 6.7 / 11.9 | 2.5x / 2.2x |
| battle | render JS | 11.4 / 11.8 / 12.4 | 2.7 / 2.8 / 3.1 | 4.2x / 4.2x |

- Checksums equal on both engines in all four runs (map `16,24,8906,929`, battle
  `2605061,41877,action,2`): the same game state, frame for frame.
- Battle JS per frame (update + render, mean) drops from 26.6 ms to 9.5 ms.
- Whole run (boot + both phases): QuickJS 81 s, JSC 31 s. Game scripts compile+run: 1.67 s vs
  1.10 s. JSC context creation 40 ms (first) / 4 ms.
- Longest frames in the measured phases: map update 177 ms and 318 ms (JSC rounds 1, 2), 276 ms
  and 278 ms (QuickJS); battle update 95 / 78 ms (JSC), 162 / 164 ms (QuickJS). On the PC the
  same frames peak at 7 ms (JSC) and 29 ms (QuickJS), so the console spike is not explained yet.
- Peak RSS (getrusage high-water mark): 240 MB with JSC. The QuickJS figure in the same launch
  is the JSC one (JSC ran first); QuickJS alone, in the earlier launch, peaked at 84 MB.

Criteria so far:
- (a) Strong evidence, proof in the next run: a 2.5x to 5x speed-up is far beyond what the
  interpreter gives. Measured on the PC with `JSC_useJIT=false` (LLInt only), same bench: map
  update p50 2.7 ms against QuickJS 3.0 to 3.4 ms, battle about level (1.5 to 1.8 ms against
  1.4 to 1.5 ms). On the PC with the JIT on, JSC reports compiles in every tier (Baseline ~2250,
  DFG ~2700, FTL ~430 per run). The next console run logs the same reports.
- (b) **Met**: map 4.0x to 6.5x, battle 2.2x to 4.2x, against the 1.6x asked.
- (c) **Open**: the longest frames above 100 ms need explaining (compile, GC or game work). The
  next run gives the frame index of each phase's longest frame on both engines (`maxAt`), logs
  every frame over 50 ms, and writes JSC's compile-time and GC reports into
  `/data/mvmz-ps4/jsc-datalog.txt` with a marker per frame.
- (d) **Open**: about 155 MB more than QuickJS in this headless setup (heap sized by JSC from the
  machine's RAM; on the PC it reaches 375 to 430 MB). The JS heap is ~49 MB live of a ~190 MB
  capacity on the PC; JSC's `forceRAMSize` option can cap the heap if the room is needed.

### 12.1 Second console run: compile and GC reports (2026-12-13)

Same build plus the in-memory dataLog (`spike/jsc/jsc_datalog.cpp`): JSC's reports go into one
buffer under WTF's lock, with a marker per frame, and are written to `jsc-datalog.txt` after each
JSC run. (The first attempt wrote them straight to a file; WTF writes its log unbuffered, and the
JSC runs grew from 31 s to 90 s with frames of 4 to 7 s.) Reports on: `JSC_reportCompileTimes=1`,
`JSC_logGC=1`. QuickJS ran first this time. With the reports on, JSC still took 31.9 s and 31.2 s
per run (QuickJS 81.5 s, 81.4 s); speeds and checksums as in §12.

Compiles per JSC run, all on the console: Baseline ~2,520, DFG ~2,620, FTL ~370 (plus one FTL
OSR-entry compile). 20 GC cycles per run.

Frames over 50 ms in the measured windows (after the warm-up; bench frames ~339 to 938 map,
~1305 to 2204 battle): JSC 14 per run, QuickJS 105. Side by side, ms (`-`: under 50 ms):

| frame | phase | JSC 1 | JSC 2 | QuickJS 1 | QuickJS 2 | in the JSC frame |
|---|---|---|---|---|---|---|
| 356 / 359 | map | 82 | 91 | - | - | FTL compiles (~80 ms), GC |
| 502 | map | 89 | 98 | 284 | 286 | game work, DFG 30 to 40 ms |
| 508 / 512 | map | 123 | 73 | 79 | 79 | GC only (slices 17 to 18 ms) |
| 662 | map | 186 | 92 | 286 | 287 | game work + FTL 190 ms (run 1) / 153 ms |
| 664 | map | - | 101 | 76 | 76 | FTL 113 ms, GC |
| 822 | map | 177 | 185 | 283 | 285 | game work + FTL 190 to 206 ms |
| 1393, 1641, 1945, 1970, 1972, 2150, 2189 | battle | 54 to 82 | 54 to 79 | 96 to 181 | 97 to 176 | game work (some FTL) |
| 1532, 1848, 2140, 2152 | battle | 52 to 94 | 54 to 58 | - | - | GC, or FTL + GC finalize |

- Most long JSC frames are the game's own heavy frames, 2x to 3x shorter than on QuickJS.
- Frames 502, 662 and 822 are the same kind of frame (~285 ms on QuickJS). With DFG work only
  it takes 89 to 98 ms on JSC; with 150 to 200 ms of FTL compiles it takes 177 to 186 ms. So
  about 90 ms of those frames is compile work landing on the game thread, although JSC compiles
  on its own threads.
- Why: JSC sees **one core** on the console. `WTF::numberOfProcessorCores()` uses
  `sysconf(_SC_NPROCESSORS_ONLN)` and got 1, so it starts one DFG thread, one FTL thread and one
  GC marker (`numberOfGCMarkers=1`); on the PC it starts 2, 7 and 8. Whether the threads also
  share the game thread's core (affinity) is not known yet.
- Loading frames are far longer (first frame ~2.0 s, map start 1.2 s, battle start 0.76 s, all
  full of compiles), but they fall outside the measured windows and behind a black screen.
- Peak RSS: QuickJS alone 83.8 MB, JSC 259.5 MB in the same launch: +176 MB (includes a 32 MB
  dataLog buffer, of which ~2 MB is touched).

Criteria after this run:
- (a) **Met**: Baseline, DFG and FTL all report compiled code on the console.
- (b) **Met** (§12).
- (c) **Not met yet**: in the measured windows, two map frames take 177 to 186 ms on JSC, about
  90 ms of it FTL compile work on the game thread (the same frames take ~285 ms on QuickJS). GC
  alone costs up to ~90 ms in one frame (508). Next run: tell JSC the core count
  (`WTF_numberOfProcessorCores` in `jsc-trial.txt`, read before JSC starts) and log the threads'
  CPU affinity; if the threads share one core, pin them to the others.
- (d) **Open**: +176 MB against QuickJS; the room the game leaves is still to be measured.

### 12.2 Third console run: JSC told it has 6 cores (2026-12-13)

`WTF_numberOfProcessorCores=6` in `jsc-trial.txt`: JSC starts 3 Baseline, 2 DFG and 5 FTL
compiler threads and 6 GC markers (1, 1, 1 and 1 before). Same build otherwise.

| | 1 core (§12.1) | 6 cores |
|---|---|---|
| JSC run time | 31.9 s / 31.2 s | 33.8 s / 35.2 s |
| map update p50 / mean (ms) | 5.6 / 6.5 | 6.8 to 7.0 / 8.0 to 8.9 |
| frames over 50 ms / over 100 ms in the measured windows | 14 / 2 to 3 | 16 to 17 / 7 |
| longest measured frame | 186 ms | 248 ms |
| total compile time per run, DFG / FTL | 12.4 to 12.9 s / 16.0 to 16.4 s | 21.1 to 22.9 s / 38.4 to 41.6 s |

The compile counts are the same (~2,520 / 2,620 / 380 per run), but each compile takes about
twice as long, and the game thread gets slower. With six times the threads, no more CPU is to be
had: the threads very likely share one or two cores with the game thread. The new 200 ms frames
are FTL compiles finishing around a GC cycle.

Next build: `spike/jsc/jsc_cpus.c` logs the process's and the game thread's CPU masks, and wraps
`pthread_create` so every thread JSC starts logs its CPU and mask. With `MVMZ_TRIAL_SPREAD=1` the
game thread stays on its own core and new threads get the process's other cores.

### 12.3 Fourth console run: CPU masks (2026-12-13)

Same settings as §12.2 plus `MVMZ_TRIAL_SPREAD=1`. Speeds as in §12.2 (map update p50 6.6 ms,
longest measured frames 210 to 230 ms), because the spread could not be applied:
- The FreeBSD cpuset syscalls fail with ENOSYS (78) on the console, so no mask was read or set.
- `sysconf(_SC_NPROCESSORS_ONLN)` returns 8 in our code, so JSC's count of 1 comes from
  elsewhere in its build (`WTF_numberOfProcessorCores` overrides it in any case).
- JSC's threads start on cores 0 to 5 (logged per thread); the game thread runs on core 2 at
  start and on core 0 after the first JSC run. So the threads are **not** confined to one core.
- JSC sets thread priorities only on Darwin (`ThreadQOS`), so its compiler and GC threads run at
  the game thread's priority and take turns with it whenever they share its core.

Next build: libkernel's `scePthreadGetaffinity`/`scePthreadSetaffinity` and
`scePthreadGetprio`/`scePthreadSetprio` instead of the cpuset syscalls, the same spread option,
and `MVMZ_TRIAL_HELPER_PRIO` to run JSC's threads below the game thread.

### 12.4 Fifth console run: crash in libc++abi's static-init guard (2026-12-13)

With libkernel's calls the spread works: the app may use cores 0 to 5 (`0x3f`, priority 700 for
every thread), the game thread went to core 2 alone (`0x4`) and JSC's threads to `0x3b`. JSC's
first run then aborted as its threads started: `abort` from `__cxa_guard_acquire` ("detected
recursive initialization"), called from WTF's `myThreadData()` (ParkingLot) on a new
AutomaticThread (backtrace symbolized from the console's crash report; the binary loads at
0x400000).

Cause: libc++abi tells threads apart with `syscall(SYS_gettid)`, and OpenOrbis' `syscall.h`
defines `SYS_gettid` as `__NR_getpid`: every thread gets the process id. The first time two
threads initialise the same function-local static at once, the waiting one sees its own id as
the owner and aborts. Earlier runs got away with it because the threads rarely started truly
in parallel; the full app would have hit it sooner or later. Fix:
`patches/libcxx/0002-libcxxabi-18-ps4-threadid.patch` (`scePthreadGetthreadid()`), applied by
`build-libcxx-ps4.sh`; the trial starts with a test (six threads on one slow static: one
construction, no abort).

Also: the log came out spliced and repeated when several threads logged at once; `mvmz_log` now
writes under its lock. And JSC's single core is our libc++ patch at work: it undefines
`__FreeBSD__` (musl paths), so WTF's `OS(FREEBSD)` is false and `numberOfProcessorCores()` falls
back to 1.

### 12.5 Sixth console run: spread with the guard fixed (2026-12-13)

The guard test passes on the console (six threads, one construction) and all four runs finish.
Game thread alone on core 0 (`0x1`), JSC's threads (6-core counts, as §12.2) on cores 1 to 5:

| | 1 core (§12.1) | 6 cores (§12.2) | 6 cores, spread |
|---|---|---|---|
| map update p50 (ms) | 5.6 | 6.8 to 7.0 | 6.6 to 6.8 |
| battle update p50 (ms) | 4.4 | 4.4 to 4.6 | 4.3 to 4.4 |
| measured frames over 100 ms | 2 to 3 | 7 | 7 to 9 |
| longest measured frame (ms) | 186 | 248 | 208 / 334 |
| DFG / FTL compile time per run (s) | 12.4 to 12.9 / 16.0 to 16.4 | 21 to 23 / 38 to 42 | 20.1 / 34.6 to 36.0 |

With five cores of their own the compiler threads are as slow as when they shared, and the game
thread is no faster: the threads do not lose time to each other's cores but to something they
share. The likely one: JSC on the PS4 uses system malloc (`USE_SYSTEM_MALLOC`, libpas is not
enabled for this port), which is the OpenOrbis libc's malloc, linked statically, musl-based, with
one lock for the whole process. Compiler threads allocate heavily, and the game thread's own
allocations wait behind them.

Next run: a malloc test at start (`jsc_cpus_malloc_bench`, the same work on 1, 2, 4 and 5
threads; with one lock the total rate does not grow), and JSC back to one thread per tier with
the game thread on its own core.

### 12.6 Seventh console run: malloc test; one thread per tier, game thread alone (2026-12-13)

Malloc test at start (`jsc_cpus_malloc_bench`, 400,000 malloc+free per thread, 16 to 511 bytes):

| threads | 1 | 2 | 4 | 5 |
|---|---|---|---|---|
| total rate, M ops/s | 2.3 | 0.9 | 0.5 | 0.6 |

The total rate falls to a quarter with four threads: the system malloc (OpenOrbis libc, one
lock) serialises every thread that allocates and loses most of its time handing the lock over.
This is why more compiler threads made the compiles and the game thread slower (§12.2, §12.5).

Then JSC with one thread per tier (default counts: 2 Baseline, 1 DFG, 1 FTL, 1 GC marker) and
the game thread alone on core 0 (`MVMZ_TRIAL_SPREAD=1`), JSC's threads on cores 1 to 5:

| | 1 core (§12.1) | 1 core, spread |
|---|---|---|
| map update p50 / mean (ms) | 5.6 / 6.5 to 6.8 | 5.4 / 6.4 to 6.5 |
| measured frames over 50 / over 100 ms | 14 / 2 to 3 | 15 / 1 |
| longest measured frame (ms) | 185 to 186 | 126 / 100 |
| frames 502, 662, 822 (QuickJS ~285 ms) | 89 to 186 | 85 to 95 |

- The game's heavy frames no longer grow when FTL compiles: compile work stays off the game
  thread once nothing else runs on its core.
- The 126 ms frame (601, run 1; 615 in run 2 at 89 ms) is a GC cycle's end with no compile in
  it; QuickJS takes under 50 ms there. The 100 ms one (1970, run 2) is a heavy game frame
  (175 ms on QuickJS) with an FTL compile.

Criterion (c), compile stalls: **met in this setup** (no measured frame over 100 ms because of
compiles; one at 100.4 ms is game work plus FTL). GC still costs up to ~126 ms in one frame, and
every thread allocating through one lock remains the limit. Next: an allocator that scales
across threads (one with per-thread caches in place of the libc malloc, or JSC's own libpas).

## 13. One allocator: mimalloc on the PS4 (2026-12-13)

User decision (2026-12-13): mimalloc for the whole program, the libc's malloc never linked or
mixed in. mimalloc 3.7.2 (MIT, pinned in `scripts/fetch-deps.sh`, our changes in
`patches/mimalloc/0001-ps4-port.patch`), built in `cmake/deps.cmake` with `MI_MALLOC_OVERRIDE` into
every PS4 program (app, JSC trial, spike app).

### 13.1 How it is enforced

- **At link time** (`cmake/check-allocator.sh`, after every PS4 link, with the link map): fails if
  any of the libc's allocator objects (`malloc.lo`, `lite_malloc.lo`, `aligned_alloc.lo`,
  `posix_memalign.lo`, `valloc.lo`, `memalign.lo`, `malloc_usable_size.lo`) is linked, if the program
  imports Sony's `sceLibcMspace*`, if malloc, free, calloc, realloc, memalign, aligned_alloc,
  posix_memalign, valloc, malloc_usable_size or reallocarray is not defined in the program itself, or
  if the program has prioritised constructors (below). Our old compat `malloc_usable_size.c` (Sony's
  mspace) is gone; QuickJS's accounting uses mimalloc's.
- **At start-up** (`src/platform/ps4/alloc_check.c`, app and JSC trial): strdup, vasprintf, a FILE
  from fopen, getline's line, posix_memalign, aligned_alloc, memalign, valloc, calloc, realloc must
  be mimalloc's (`mi_any_heap_contains`) and are freed through it (free, fclose); the same from a new
  thread. Console: "one allocator (0 failure(s))" in every run since. A failure ends the app
  (with a notification) before any game runs. The new thread's thread-local line is reported, not
  counted: on the console it read zeroed (§13.2) up to the build of 2026-12-14 morning, and reads its
  initial value since the next one (the first with a second thread-local of ours, the JIT probe's
  flag); why it changed is not known. mimalloc works either way: its thread pointer starts NULL.

### 13.2 What the console needed (port, all in the patch)

| finding (console) | consequence |
|---|---|
| page size 16 KB (`getpagesize`, `sysconf`) | mimalloc takes it from sysconf |
| no `sysctl` for the app (`sysctlbyname`, `sysctl`: ENOENT), no `getpagesizes`, no `arc4random_buf` | FreeBSD paths off; random seed from time and addresses |
| **a new thread's thread-locals start zeroed**, not from their initial values | mimalloc's per-thread heap pointer starts NULL (`MI_THEAP_INITASNULL`): the first malloc on any new thread crashed before |
| **`madvise` (MADV_FREE, MADV_DONTNEED, posix_madvise) returns 0 and frees nothing**; mapping over the range (`MAP_FIXED`) frees at once | decommit = map PROT_NONE over it, reset = map read/write over it |
| **the OpenOrbis linker script keeps only `.init_array`**: `constructor(101)` lands in `.init_array.101` and never runs | mimalloc's start-up hook without a priority; before that it stayed "preloading" and never purged |
| `MAP_ALIGNED`, `MAP_ALIGNED_SUPER`, PROT_NONE reserve then mprotect commit: all work | portable over-allocate-and-trim kept; lazy commit (reserve, commit on use) |
| **the process may map ~1.7 GB of plain memory in all** (below) | arenas of 128 MB, not 1 GiB (app: 404 MB mapped, was 1044) |

### 13.3 Speed (before: system malloc, run A; after: mimalloc, runs B to F)

| | before | after |
|---|---|---|
| malloc test, M ops/s, 1 / 2 / 4 / 5 threads | 2.3 / 0.9 / 0.5 / 0.6 | 48.8 / 93 to 97 / 159 to 176 / 176 to 210 |
| JSC map update p50 / mean (ms) | 5.5 to 5.7 / 6.4 to 6.7 | 4.5 to 4.7 / 4.9 to 5.1 |
| JSC battle update p50 (ms) | 4.4 | 3.8 to 3.9 |
| JSC longest measured frame (ms) | 104 to 163 | 51 to 98 (most runs 52 to 82) |
| JSC longest GC finalize (ms) | 37 to 42 | 2.7 to 2.9 |
| JSC run (s) | 31 | 23.5 |
| QuickJS (trial) map / battle update p50 (ms) | 25.0 / 11.1 | 24.8 to 25.0 / 11.0 to 11.1 |
| app mz-visu map / battle update p50 (ms) | 25.7 / 11.8 | 25.3 to 25.9 / 11.6 |
| app mz-visu battle render p50 (ms) | 28.5 | 26.4 to 27.1 |
| app mv-coffin map update / render p50 (ms) | 6.0 / 4.8 | 5.9 / 4.5 |

The GC's long frames were the finalize phase freeing through the one-lock malloc. Criterion (c) now
holds without any thread setup beyond the defaults.

### 13.4 Memory

Peak resident (getrusage; the app's includes 512 MB of direct memory for the GPU):

| | before | mimalloc, no purge (B, C) | mimalloc, purge working (E) | purge options (F) |
|---|---|---|---|---|
| app mz-visu | 747 MB | 773 / 772 MB | 771 MB | |
| app mv-coffin | 754 MB | 789 / 786 MB | 779 MB | |
| trial, QuickJS run | 84 MB | 93 MB | 93 MB | 92 MB |
| trial, JSC run | 263 MB | 347 / 337 MB | 343 MB | 338 MB |

- With purging working, mimalloc gives memory back: after a JSC run a full collect takes committed
  memory from 348 to 73 MB (allocated 55 to 62 MB).
- The JSC peak is live memory, not mimalloc's cache: at the peak 313 MB is allocated of 348 MB
  committed. The purge options (`purge_delay=0`, `page_full_retain=0`, `arena_purge_mult=1`) lower the
  peak by 5 MB for 12 times the purge calls and a slightly slower run: not kept. Lazy commit is
  already the PS4 default.
- JSC's GC heap is nearly the same (largest at a collection: 99 to 107 MB before, 110 to 114 after);
  the rest of the +75 MB is malloc memory outside the GC heap live at once, mostly compiler work
  (hypothesis, not measured: without the lock, compiler threads and the game thread run together
  and hold more at the same time). Accepted: the app is +3 to +4 %, JSC +29 %, and both fit (13.5).

### 13.5 Criterion (d): what the app really has

- The kernel's "flexible memory available" (255 MB) never moves when the process maps and
  touches memory: plain mmap memory is not charged to it, so it is not the limit.
- Direct memory: 768 MB, of which the GPU setup takes 512 MB (256 MB left in one block).
- Measured limit (`launch.txt mem-limit`, map and touch 64 MB at a time): mmap refuses with EINVAL
  once **~1.68 GB** of plain memory is mapped in all (twice: 1044 + 640 MB with 1 GiB arenas, 404 +
  1280 MB with 128 MB arenas; address hints elsewhere refused too). Reserved (PROT_NONE) ranges
  count. The process was never killed: the limit is a mapping budget, not free RAM.
- The app maps 404 MB with QuickJS (263 MB resident). The JSC trial maps 632 MB against 184 MB for
  QuickJS alone (+448 MB, including the 64 MB JIT reservation). Full app with JSC, estimated: about
  850 MB of 1680 MB mapped, about 510 MB resident plus the GPU's 512 MB. **Criterion (d) met**, with
  about 800 MB of mapping budget left.

## 14. Go on JSC, staged; milestone 2 (user decision, 2026-12-13)

**Decision:** go on JavaScriptCore, staged, with one more checkpoint before the rest of the
bindings move. QuickJS stays a build option and the fallback.

**Milestone 2 (checkpoint): the WebGL binding first.**
- An engine layer (`src/js/mvmz_js.h`, §5) between our bindings and the engine, implemented for
  QuickJS (today's behaviour, ctest green) and for JSC's C API.
- The WebGL binding moves to the layer, plus the minimum the real render of mz-visu needs on JSC
  on the console. Canvas 2D, NW.js and audio stay stubbed on JSC until the checkpoint passes.
- Measured on the console, map and battle (mz-bench's phases): the **full frame**, two updates +
  render + present, on JSC.
- Measured: the **cost of one native call** through JSC's C API against QuickJS, with a
  microbenchmark of WebGL-shaped calls.

**Checkpoint criterion:** mz-visu's full frame stays under **~28 ms** on JSC on the console (margin
under the 33 ms of 30 fps), map and battle. Only then do Canvas 2D, NW.js and audio move to JSC.

**Also in milestone 2:**
- JIT executable memory: the size of JSC's executable pool on the PS4, and whether it counts in the
  ~1.68 GB mapping budget (§13.5). Set explicitly (64 to 128 MB) and logged.
- With mimalloc in, retest 2 DFG compiler threads, the game thread still alone on its core: the
  "one thread per tier" result (§12.6) came from the allocator's lock.
- JSC, ICU and libc++ built reproducibly from a clean checkout by the repo's normal build (pinned
  sources fetched by `scripts/fetch-deps.sh`, patches in the repo), not only by the spike scripts.
- GPL compliance for releases: a package with JSC (LGPL) and mimalloc ships with its exact source.
  Each GitHub release that ships JSC gets a source archive attached: the pinned WebKit release, ICU,
  LLVM's libc++, mimalloc, all our patches and the build scripts (§14.1).

**Order:** these docs; the JIT pool and DFG retest (one console run); the gl-call microbenchmark;
the engine layer with QuickJS behind it; WebGL on it; JSC behind it; the console checkpoint. The
build and source-archive work runs alongside. Pushed after each session.

### 14.1 Source archive for releases (plan; done, §14.4)

- `scripts/make-source-archive.sh <version>` writes `mvmz-ps4-<version>-sources.tar.xz`: this repo
  at the release tag (`git archive`), plus each third-party source exactly as the build fetched it
  (the pinned release archives or commits from `scripts/fetch-deps.sh`, with their SHA-256), plus a
  `SOURCES.md` listing every component, its licence, its pin and our patches against it.
- The release checklist (docs) gets one line: attach that archive to the GitHub release next to
  the pkg, for every release whose pkg contains JSC or mimalloc. The release notes say where the
  source is (LGPL-2.1 §6, GPL-3.0 §6).
- The archive must rebuild the pkg: the build from it is checked once per release from a clean
  directory (same script the repo's build uses).

### 14.2 Run G: JIT pool, 2 DFG threads, native-call cost (console, 2026-12-13)

One launch of the JSC trial (mz-visu headless, mimalloc, spread threads, 2 DFG compiler threads,
mapping-limit test at the end). The comparison with the default thread counts is run E (§13.3:
same build settings, `MVMZ_TRIAL_SPREAD=1`, defaults), so the second queued launch was not needed.

**JIT executable pool.** JSC's default on x86-64 is **1 GB**, reserved in one anonymous mmap
(`ExecutableAllocator.cpp`, `fixedExecutableMemoryPoolSize`). The trial now sets
`JSC_jitMemoryReservationSize` to **96 MB** and logs it. After a JSC run the log shows one
executable mapping of 96.0 MB, **flexible** memory, 13.0 MB of it resident (the JIT code mz-bench
needed). It **counts in the ~1.68 GB budget**: with 663.9 MB of flexible mappings in place (the
pool included), the limit test mapped 1024 MB more and was refused at the next 64 MB step, so the
total reached 1688 MB, the budget measured in §13.5. With the default size the pool alone would
take 1 GB of the 1.68 GB, so the explicit size is required, and the app must set it too.

**2 DFG compiler threads** (game thread alone on its core, others spread):

| JSC, mz-visu headless | run E (defaults) | run G (2 DFG threads) |
|---|---|---|
| map update p50 / p90 (2 runs) | 4.54-4.60 / 5.20-5.25 ms | 4.54 / 5.12-5.15 ms |
| battle update p50 / p90 | 3.82-3.84 / 10.0 ms | 3.85-3.87 / 9.8 ms |
| boot phase frame mean | 10.5 ms | 10.4 ms |
| whole JSC run | 23.6-23.7 s | 23.4-23.6 s |
| peak RSS | 335 MB | 338 MB |

No measurable difference: the default (1 DFG thread) stays. The allocator was the bottleneck in
§12.6; with mimalloc, a second DFG thread has nothing left to win on this workload.

**Native-call cost** (`spike/jsc/callbench.c`): WebGL-shaped natives that decode their arguments
as `src/webgl/webgl.c` does, without the GL call; ns per call after the warm-up, minus the empty
loop, best of 3 × 200 000 calls. JSC three ways: its C API (`JSObjectMakeFunctionWithCallback`);
the same C callbacks through a C++ trampoline (`spike/jsc/jsc_fastcall.cpp`, a
`JSNativeStdFunction` that keeps JSC's lock held and reads the arguments from the call frame); and
that plus numbers and `undefined` read and written inline (a `JSValueRef` is the encoded value on
64-bit; checked against the API at start, with the API as fallback).

| ns per call | QuickJS PC | PS4 | JSC C API PC | PS4 | trampoline PC | PS4 | + inline values PC | PS4 |
|---|---|---|---|---|---|---|---|---|
| `nop()` | 11 | 88 | 54 | 768 | 4 | 29 | 5 | 28 |
| `uniform4f(loc, 4 numbers)` | 21 | 195 | 228 | 2995 | 90 | 805 | 8 | **86** |
| `drawElements(4 numbers)` | 21 | 135 | 179 | 2627 | 54 | 606 | 5 | **49** |
| `bufferSubData(2 numbers, Float32Array)` | 21 | 170 | 149 | 2077 | 49 | 482 | 23 | 236 |
| `bindTexture(n, object)`: keeps a reference | 21 | 146 | 152 | 2447 | 50 | 528 | 50 | 534 |
| `createTexture()`: new wrapped object | 44 | 305 | 152 | 1683 | 68 | 515 | 69 | 518 |

- The C API is **10 to 20 times** QuickJS on the console: it releases JSC's lock around each
  callback, and every API call inside the callback takes it again (~190 ns each on the PS4, where
  thread-local access is slow). At 2 to 3 µs a call, a frame of a few thousand gl calls would lose
  several ms. Not usable for the WebGL binding as is.
- Through the trampoline with inline numbers, the common calls are **cheaper than QuickJS**
  (uniform4f 86 against 195 ns, drawElements 49 against 135).
- Still slower than QuickJS: storing a reference (`JSValueProtect`, 534 ns) and creating a wrapped
  object (515 ns), plus the typed-array access (236 ns, two API calls). The JSC side of the engine
  layer does these through JSC's C++ API in the same shim (a write-barriered slot on the context
  object instead of protect; the array's vector pointer read once), to be measured again.

**Consequence for the engine layer:** natives keep one C signature on both engines (the C API's
`(ctx, function, this, argc, argv, exception)` shape, which the trampoline calls), with the value
helpers (`to number`, `undefined`, private pointer) inline; the JSC build registers them through
the trampoline, never through `JSObjectMakeFunctionWithCallback`.

### 14.3 Engine layer, WebGL on JSC, and the checkpoint (run H, console, 2026-12-13)

**Engine layer** (`src/js/mvmz_js.h`, commit ef149e3). The bindings use one header. On QuickJS it
maps inline onto the calls they made before (`src/js/mvmz_js_qjs.c` for classes): screenshots of
mz-visu byte-identical to the old binding, ctest green. On JSC (`src/js/mvmz_js_jsc.cpp`):
- natives are `JSNativeStdFunction`s that keep JSC's lock and read the call frame (§14.2);
  numbers, booleans, null and undefined are encoded and read inline;
- our objects are plain JSC objects (`MvmzObject`, a `JSDestructibleObject` holding the opaque
  pointer and class id), not the C API's class objects: those set `ProhibitsPropertyCaching`, so
  every `gl.method` lookup on them would miss the JIT's inline caches;
- stored references (`mjs_ref`: WebGL's binding shadows, the canvas) are protected values; a
  rebind of the same object costs nothing. A context and its canvas reference each other through
  a protected value, so contexts live as long as their VM (as on a page);
- finalizers may run outside a WebGL call, so the GL objects of collected WebGL objects are deleted
  at the next WebGL call, and at the end of a JSC runtime;
- the JSC side has its own symbol names (`mjs_jsc_*`, `mvmz_webgl_jsc_*`), so one program links
  both engines (the fallback of §6 can be a run-time choice).

`src/webgl/webgl.c` and `spike/render.c` compile once per engine. The JSC trial's render mode
(`MVMZ_TRIAL_RENDER=1`) runs mz-bench with the real binding and real image decoding on both
engines (Canvas 2D, audio: no-op on both). PC: same checksums, and the map and battle frames are
byte-identical between QuickJS and JSC.

**Full frame** (`spike/fullframe.c`): per measured frame, the frame loop (tasks + one update +
render) + one more update + present, i.e. a 30 fps frame with two updates. On the PS4 the
present is a swap with interval 0, which waits only when the GPU is behind.

Run H, mz-visu, two runs per engine (both runs agree within 1 ms; ms):

| full frame | QuickJS map | JSC map | QuickJS battle | JSC battle |
|---|---|---|---|---|
| mean | 76.7 | **22.2 / 21.9** | 57.5 | **23.2 / 22.5** |
| p50 | 67.6 | **21.3** | 50.1 | **20.5** |
| p90 | 107.2 | **21.9** | 78.7 | **26.6-26.9** |
| p99 | 116 | 36-41 | 200 | 70-72 |
| frames > 28 ms | 600 of 600 | 16-23 of 600 | 900 of 900 | 58-79 of 900 |
| frames > 33.3 ms | 600 | 13-15 (2-2.5 %) | 900 | 27-38 (3-4 %) |
| update (×2) | 27.0 | 5.0-5.1 | 14.7 | 5.3-5.7 |
| render (JS + GL calls) | 22.4 | 3.7 | 28.0 | 6.1 |
| present | 0.07 | 8.1 | 0.07 | 5.7 |

- JSC: update 5.4× and render 6× faster than QuickJS on the console; whole run 47 s against 113 s.
- With JSC the CPU side outruns the GPU: present now waits 6-8 ms for the GPU (QuickJS never
  waits). Two updates + render on the CPU are ~14-17 ms; the full-frame figure, which adds the
  wait, is the conservative one.
- **Checkpoint: met for the steady state** (mean, p50 and p90 under 28 ms on map and battle). The
  tail is not: 2-4 % of frames over 33 ms. JSC's log puts JIT compiles (and some GCs) in those
  frames; most fall in the first frames of a phase (warm-up) and around the scene change to the
  battle (a black-screen transition). To follow up with the real app.
- Memory, JSC run with rendering: 930 MB of flexible mappings (budget ~1.68 GB, §13.5), JIT pool
  96 MB (12 MB used), mimalloc 496 MB allocated at peak (decoded images live in ArrayBuffers that
  JSC frees later than QuickJS: JS heap 100 MB plus 78 MB "extra"). QuickJS run: 546 MB mapped.
- GL errors: one `GL_INVALID_VALUE` per run on both engines (also on QuickJS), one
  `GL_INVALID_OPERATION` in the first JSC run; logged once each, not yet traced.

### 14.4 Reproducible build, source archive, image memory, ports (2026-12-13)

**Build from a clean checkout.** JSC is part of the repository's normal build:

- `scripts/fetch-deps.sh --jsc` fetches WebKit (tag webkitgtk-2.54.4, commit 9b6e0c31), LLVM
  (llvmorg-18.1.3, c13b7485) as sparse partial clones of only the folders the build reads, and
  ICU 78.3's release archives (SHA-512 as published); pins are checked, our patches
  (`patches/webkit`, `patches/libcxx`) applied to a clean tree, and left alone when already
  applied (so builds do not start over).
- `scripts/build-jsc.sh ps4|pc` builds libc++ 18, ICU (trimmed data) and JSC into
  `build-jsc-<target>/`; each part has a stamp (its pin, patches, toolchain files and the
  function that builds it) and is rebuilt only when one changes. `scripts/build-ps4.sh --jsc`
  runs it (and SDL2 on the first build) and passes the three folders to CMake.
- Checked from a fresh clone with an empty source folder: fetch 47 s, build ~25 min (16 threads),
  both eboots built. The spike scripts (`spike/jsc/build-*.sh`) are gone; their toolchain files
  are in `cmake/jsc/`.
- Change: JSC now compiles against our ICU's headers. Before, it compiled against PacBrew's
  (`UCONFIG_NO_FORMATTING`) and linked ours.

**Source archive.** `scripts/make-source-archive.sh <version>` writes
`out/mvmz-ps4-<version>-sources.tar.xz` (72.6 MB): the repository at the release commit, every
third-party tree the PS4 build compiles, unpatched, at its pin (`.mvmz-pin` files; WebKit and
LLVM only the folders the build reads), the ICU archives, and `SOURCES.md` (component, upstream,
pin, licence, our patches, how to build). The build scripts accept these trees without git.
`--check <archive>` unpacks it in a new folder and builds the app and the JSC trial from it; it is
run without network (`unshare -rn`).

**Image memory and the collector.** Images and canvases already hold their pixels in ArrayBuffers
(decoded images, canvas surfaces, getImageData), which JSC counts by itself: run H's "extra 78
MB". Not counted were GL storage (textures, buffers, renderbuffers) and decoded audio. The layer
now has `mjs_set_extra_memory(obj, bytes)`: on JSC the growth is reported as allocated and the
total as visited when the object is marked (`MvmzObject` got a visitChildren), as WebCore does
for its own objects; on QuickJS it does nothing (refcounting frees them). The WebGL binding
reports texture level-0 storage, buffers (GL storage and our copy) and renderbuffers; audio
reports each decoded buffer's PCM. `MVMZ_JSC_EXTRA_MEMORY=0` turns it off for comparisons.
mz-visu before/after: run I (below). mv-coffin cannot run in the headless JSC harness (it needs
NW.js's `Buffer`): its comparison comes with the app on JSC.

**Slow frames.** mz-bench now also reports its warm-up frames, and `SLOWFRAMES` splits each
phase's frames over 33.3 ms into the first 10 s of game time (a 30 fps game: a frame lasts
max(full frame, 33.3 ms)) and the rest, with the rest's rate per minute and the first late ones
listed. Run I uses phases of 2700 frames (90 s).

**Ports to the engine layer.** Canvas 2D (`c2d.c`), audio (`audio_js.c`), NW.js (`fs`, `zlib`,
`hash`, `lzstring`), image decoding and text now compile for both engines (the JSC side as
`spike/jsc_runtime`, not linked yet); QuickJS stays the default build and ctest passes. Layer
notes: values kept across calls by worker jobs are refs; `mjs_get_bytes_kept` for pointers kept
beyond the call (a small JSC typed array's bytes move when a script first reads its `.buffer`);
`mjs_to_utf16` for lz-string.

**The app on JSC.** The loop (`loop.c`: queued callbacks kept with `mjs_keep`), the runtime host
(`runtime.c`) and `jshost.c` are on the layer too. Runtime-level layer calls: `mjs_new_engine`
(JSC: a global context; the JIT pool is set to 96 MB here, before JSC reads its options),
`mjs_eval_script` (JSC compiles lazily: the SCRIPT log shows parse+run), `mjs_run_gc` (JSC: a
full synchronous collection), `mjs_heap_bytes`, `mjs_set_date_now` and `mjs_set_rejection_tracker`
(JSC's own unhandled-rejection callback, called once the microtask queue is empty: the same rule
the runtime applied to QuickJS's tracker). `Date` on JSC reads the host clock through a new WebKit
patch (`patches/webkit/0007-date-clock-hook.patch`), as QuickJS does through its patch: the
monotonic clock anchored once, and the tests' virtual clock. Not on JSC: the sampling profiler
(QuickJS's interrupt handler; JSC has its own) and QuickJS's GC observer. `strres.c` keeps its
own small QuickJS sandbox (it runs the obfuscator's string decoder under a memory and time limit),
so the JSC app still links QuickJS for that.
Targets (built when JSC is configured): `mvmz_jsc` (PC program; ctest runs every API test on it
too, as `jsc_api_*`) and `mvmz_app_jsc` (PS4: `scripts/build-ps4.sh --jsc`, then
`scripts/make-pkg.sh app-jsc`, title MVMZ00002 next to the QuickJS app). The PS4 app on JSC
keeps the game thread alone on its core and starts the other threads on the others
(`spike/jsc/jsc_cpus.c`, as in run G).

PC checks (2026-12-13): all API tests pass on both engines; mz-bench inside the app gives the same
checksums on both engines (mz-visu map and battle, mv-coffin map). Game update on the PC
(llvmpipe, so render times mean little): mz-visu map 3.99 -> 0.92 ms, mv-coffin 0.86 -> 0.24 ms.
Memory on the PC, mv-coffin through mz-bench: peak RSS 458 MB on QuickJS, 784-795 MB on JSC (JS
heap ~350-420 MB: decoded images in ArrayBuffers wait for JSC's collector, which on a PC with
plenty of RAM sets a large budget). Reporting GL storage changed little there (peak 784 vs 795 MB,
24 vs 25 collections); the console (run I, and the app on JSC) decides, since JSC sizes its heap
from the machine's RAM.
libunwind: the toolchain's prebuilt libunwind (12) held two local paths in assert strings; the JSC
binaries now link libunwind 18 built by `build-jsc.sh` from the pinned LLVM (bare-metal mode, the
same `__eh_frame_*` symbols, prefix map), and `scripts/release-scan.sh` checks every release
(docs/RELEASE.md).

Local paths in the JSC binaries (from the toolchain's prebuilt libunwind): fixed, see below.


### 14.5 Run I: slow frames after warm-up, GL storage reported to the GC, the GL errors (console, 2026-12-13)

mz-visu headless with rendering, JSC only, phases of 2700 frames (90 s) after 300 frames of
warm-up. I1: GL storage and audio PCM reported to JSC (`mjs_set_extra_memory`); I2: not reported
(as run H); I3: both engines, 600/900 frames, every WebGL call checked for GL errors.

| | I1 (reported) | I2 (not reported) |
|---|---|---|
| map: full frame mean / p50 / p99 (ms) | 21.9 / 20.9 / 44.7 | 21.4 / 20.9 / 33.2 |
| map: frames > 33.3 ms, first 10 s / after | 14 of 278 / 61 of 2722 (39.5 per minute) | 19 of 286 / 26 of 2714 (17.0 per minute) |
| battle: full frame mean / p50 / p99 | 22.6 / 20.3 / 70.2 | 22.0 / 20.3 / 62.7 |
| battle: frames > 33.3 ms, first 10 s / after | 41 of 267 / 96 of 2733 (61.3 per minute) | 31 of 275 / 55 of 2725 (35.7 per minute) |
| mapped (flexible) peak | 1186 MB | 930 MB |
| mimalloc allocated peak | 720 MB | 499 MB |
| JS heap at the end (extra) | 220 MB (198) | 102 MB (79) |

- **Slow frames after warm-up: well over a handful per minute** (I2: 17 on the map, 36 in
  battle). Reported to the user before any tuning. What they are:
  - periodic, from the scenario: on the map one frame of 80-113 ms every 160 frames (5.3 s;
    463, 623, 783, ... 2543), in battle every 124 frames (388, 512, 636, 760, ...). JSC's log has no
    collection in them and only a few small Baseline compiles on the game thread (0.05-0.3 ms; DFG
    and FTL compile on their own threads). The bench's walk on the map and its OK press every 10
    frames in battle repeat with these periods: game work (or our natives under it), not the engine.
  - the rest are 34-50 ms, just over the line (the full frame includes 6-9 ms of waiting for the
    GPU in present), and a few collection pauses: JSC's collector pauses are mostly < 1 ms, but 7 per
    run were over 16 ms (max 44-52 ms); 1-3 of the long frames per run hold one.
- **Reporting GL storage to the collector made memory worse**, not better: JSC counts reported
  bytes as heap size, and most of them (textures in use) stay alive, so every full collection set
  a larger budget and dead images waited longer (+256 MB mapped, more slow frames). It is now off
  unless `MVMZ_JSC_EXTRA_MEMORY=1`; the app's texture budget (GC policy "scene") collects dead
  textures. The PC showed no difference (PC JSC sizes its heap for 32 GB).
- With it off, JSC maps 930 MB against QuickJS's 546 MB (budget ~1.68 GB): run J tries the
  heap-sizing cap (`JSC_forceRAMSize` 1 GB and 512 MB against the default) and logs the RAM
  figure JSC uses on the PS4 (its sysctl calls fail there; JSC then reads sysconf or guesses 512 MB).
- **GL errors:** I3 traced them to before the game's first WebGL call in a frame ("after
  isContextLost(), draw 0"): 0x0501 on QuickJS (first run in the process), 0x0502 on JSC (second).
  Our own GL work between the game's calls (default framebuffer set-up, present) was not checked;
  it now checks each step (the set-up always, present in its first 8 frames) and names the step,
  and present's saved vertex-attribute state starts from the GL defaults. The PC (Mesa, packed
  depth/stencil) has neither error; the PS4 has no packed depth/stencil (stencil-only renderbuffer).

### 14.6 Run J: the heap cap, and the leak it uncovered (2026-12-13)

Run J (console, the I2 scenario): JSC sizes its heap for 2466 MB on the PS4 (sysconf works; only
sysctl fails). `JSC_forceRAMSize` 1 GB and 512 MB changed nothing: 6 full and 93 eden collections
in all three runs, mapped 930.2 MB, mimalloc allocated peak 498 MB, the same frame times. The JS
heap after a collection was ~100 MB, under 25 % of either figure, so the growth factor stayed 2x.

The PC with system malloc for JSC too (`Malloc=1`, as the PS4 build) and `MVMZ_MEM_LOG=N`
(malloc in use, JS heap and extra, textures, 2D surfaces, protected values every N frames;
`MVMZ_MEM_LOG_GC=1` collects first) showed why: JSC's malloc grew 438 → 812 MB over the mz-bench
run (QuickJS 283 → 393), and after a forced full collection the ArrayBuffer storage still held
249 MB. **A leak in the engine layer:** references stored by our objects (`mjs_ref`) were
protected values on JSC, and a finalizer cannot unprotect (it runs while the heap sweeps), so
every Canvas 2D surface kept its pixel buffer and state after its canvas died. Owned references
are now traced as on QuickJS (the object's visitChildren calls the class's mark callback;
`mjs_ref_set` with an owner gives the write barrier); references without an owner (jobs, the
WebGL context's bindings) stay protected until cleared.

| PC, mz-bench mz-visu, 20000 frames | QuickJS | JSC before | JSC after |
|---|---|---|---|
| peak RSS (JSC with its own allocator) | 487 MB | 925 MB | 791 MB |
| malloc in use, peak (JSC with system malloc) | 393 MB | 812 MB | 654 MB (560 with a 512 MB cap) |
| after a full collection, battle: malloc / 2D surfaces | 370 MB / 195 | - / - | 436 MB / 195 |
| mv-coffin peak RSS | 458 MB | 784-795 MB | 694 MB |

Checksums are unchanged on both games; update times are the same with and without the cap. Live
memory now matches QuickJS's within the JIT's data (+50-70 MB); what remains between collections
is garbage waiting for one, which the cap trims. Run K repeats run J with the fix (default, 1 GB,
512 MB).

GL error: run J named it, "0x0501 in present: restoring attribute 0's pointer". The PS4 driver
reads back values for attribute 0 that glVertexAttribPointer refuses when the script never set it;
present now restores only valid values (the GL defaults otherwise) and logs what it read once.

Run K (the trial with the fix): the same as run J to the megabyte (930.2 MB mapped, mimalloc peak
498 MB, 6 full and 93 eden collections, the caps changed nothing): the headless trial has a stub
Canvas 2D in JavaScript (spike/headless/browser.js), so it never had the leak. The trial measures
the engine; the app's memory is measured in the app (run L: mz-bench with 2700-frame phases on both
apps, `env MVMZ_MEM_LOG 300`; on the PS4 the line reads mimalloc's allocated bytes). The GL error is
gone: attribute 0 reads back all zeros on the PS4 when never set.

### 14.7 Run L: the two apps on the console, and where JSC's extra memory is (2026-12-13)

mz-visu, mz-bench with 2700-frame phases, virtual clock, `env MVMZ_MEM_LOG 300`, each app once:

| | QuickJS app | JSC app |
|---|---|---|
| map: fps, update mean | 19.5, 27.7 ms | 57.4, 4.4 ms |
| battle: fps, update mean | 21.8, 15.9 ms | 54.1, 5.6 ms |
| frames > 33.3 ms after the first 10 s | nearly all | map 25/min, battle 68/min |
| mapped peak / mimalloc allocated peak | 405 / 230 MB | 1061 / 571 MB |
| malloc in use on the map / 2D surfaces | 133 MB / 159 | 394 MB / 360 |

Where the gap is (PC, JSC on system malloc as on the PS4, `Malloc=1`): with `JSC_useJIT=0` JSC's
malloc follows QuickJS's (298 vs 283, 397 vs 393 MB); with the Baseline JIT alone (DFG off) it is as
high as with all tiers. It is garbage a full collection frees (436 MB after one, 640 before), but
JSC does not count it, and on a map JSC allocates little in its own heap, so it seldom collects;
nor does anything here run JSC's incremental sweeper (its timer needs a run loop we do not turn).

What was tried (PC, peak malloc in use, mz-bench mz-visu; update times unchanged in all):

| | peak |
|---|---|
| default | 657 MB |
| `JSC_forceRAMSize` 512 MB | 560 MB |
| `MVMZ_JSC_MALLOC_GC=64` (a concurrent full collection per 64 MB of malloc growth) | 610 MB |
| `MVMZ_JSC_IDLE=4` (JSC's idle work: `performOpportunisticallyScheduledTasks` before present) | 632 MB |
| both, 32 MB budget | 545 MB |
| a blocking full collection every 300 frames (the floor; ~250 ms each on the PS4) | 439 MB |

Run M: the JSC app with the cap, the 32 MB budget and idle work together on the console.

Run M (console, the JSC app with `JSC_forceRAMSize` 512 MB, `MVMZ_JSC_MALLOC_GC` 32 and
`MVMZ_JSC_IDLE` 4, against run L's defaults):

| JSC app, mz-visu | run L (defaults) | run M (all three) |
|---|---|---|
| mapped peak / mimalloc allocated peak | 1061 / 571 MB | 933 / 454 MB |
| malloc in use, end of map / end of battle | 394 / 568 MB | 377 / 420 MB |
| 2D surfaces on the map (QuickJS: 159) | 360 | 154 |
| map: fps, frames > 33.3 ms per minute after 10 s | 57.4, 24.9 | 57.2, 32.8 |
| battle: fps, frames > 33.3 ms per minute after 10 s | 54.1, 68.0 | 54.5, 58.7 |
| update max map / battle | 71 / 129 ms | 56 / 59 ms |

Seven concurrent full collections (five while the map loaded and warmed up); idle work 0.1-0.2 ms
a frame on average, up to 8 ms (an eden collection JSC estimated would fit). Memory down by
~120 MB; slow frames mixed (map +8 per minute, battle -9), within what single runs vary by (runs
J and K: +-3 per minute on the trial) or near it. The settings stay off by default until decided.
**Decided (user, 2026-12-14): on by default.** `JSC_forceRAMSize` 512 MB and the JIT pool size
(96 MB) are set by `jsc_default_options` (mvmz_js_jsc.cpp) unless the environment already names
them; the 32 MB malloc budget and idle work (cap 4 ms) are the runtime's defaults (runtime.c);
`MVMZ_JSC_MALLOC_GC=0` / `MVMZ_JSC_IDLE=0` turn them off. During play in run M the map ran 56.7-59.7
fps and the battle 51.7-56.3 fps; the frames under 10 fps are map loads. The isolated 40-65 ms
frames during play (no load) are noted in STATUS as low priority; not hunted for now.

### 14.8 One app, both engines; the compatibility pass (2026-12-14)

**One package.** `scripts/build-ps4.sh --jsc` builds the app with both engines (`mvmz_app_jsc`,
`MVMZ_DUAL_ENGINE`); `scripts/make-pkg.sh app` packs it when it is built (`MVMZ_PKG_ENGINES=quickjs`
packs the QuickJS-only app). The bindings, loop and runtime are compiled twice: QuickJS in the
`mvmz_runtime` archive, JSC in the `jsc_runtime`/`jsc_webgl` objects with `MVMZ_JS_JSC`, whose
exported names differ (`mjs_jsc_*`, `mvmz_jsc_runtime_*`, `mvmz_jsc_loop_*`,
`mvmz_audio_jsc_set_device`). `cmake/check-engines.sh` fails the link if the two define a global
name in common (else the linker would quietly take the archive's copy). The launcher reaches the
engine through `src/js/engine.h` (`mvmz_engine_quickjs`, `mvmz_engine_jsc`).

**Choosing the engine.** At start-up (after the GL) `mvmz_ps4_jit_probe` (platform/ps4/jitprobe.c,
run 3's execmem probe) maps 16 KB read-write-execute, writes `mov eax, 42; ret` and calls it, with
SIGSEGV/SIGBUS/SIGILL caught. A marker file (`jit-probe.running`) is written first: if the system
kills the process instead of signalling, the next start finds it, renames it `jit-probe.failed`,
says so on screen once and never probes again (delete the file to probe again). At game start the
engine is launch.txt's `engine`, else the game's setting, else the global one (in-game menu, "JS
engine": Auto / QuickJS / JavaScriptCore; settings.ini and settings/<game>.ini `engine=`). Auto and
JavaScriptCore run JSC only if the probe passed; then, on the game's thread, JSC itself is asked
whether its JIT is on (`mjs_jsc_jit_available`: JSC turns the JIT off if it cannot reserve its
pool). Either check failing runs QuickJS and logs why (a notice too when JSC was chosen by hand):
JSC without its JIT is slower than QuickJS and never runs on purpose. The log names the engine
("launcher: engine ...", "JavaScriptCore's JIT is on").

**Compatibility pass (PC).** `tests/scenarios/compat.js` drives a game through title, New Game, the
map (a walk), the menu and the item list, a save to the highest empty slot, a battle (troop 1, or the
first with members; nobody falls; OK every 10 frames for 600 frames), audio (the mixer's buffers and
frames, a sound effect), back to the title, Continue and load, then removes its save. Each step logs
`COMPAT <step> <json>`; Math.random is seeded and the clock virtual, so two engines must log the
same lines. Results:

| game | QuickJS | JSC | mz-bench checksums (map; battle), both engines |
|---|---|---|---|
| mv-coffin | all steps (no troop: battle skipped) | the same lines | 12,11,5384,1891; none |
| mv-yep | all steps | the same lines | 17,25,8906,926; 2699498,41787,input,1 |
| plain MZ | all steps | the same lines | 17,25,8906,930; 2698524,3610946,action,2 |
| mz-visu | all steps | the same lines | 16,24,8906,930; 2605061,41877,action,2 |

One difference was found, and it was QuickJS's: YEP_ItemCore sorts independent items with a
comparator that answers 1 for equal keys both ways. V8 (NW.js) and JSC keep such items in their
order (3041...3050); QuickJS's quicksort scrambled them in the item list. Fixed for QuickJS by
patches/quickjs-bellard/0006 (a stable merge sort that moves an element ahead only when it compares
below, as V8's TimSort does); `tests/js/array-sort.js` checks it against V8's results.
Scenario notes: YEP_SaveCore's load screen has a Load/Delete menu and a confirmation that loads
after a timer (the scenario answers each once); runs must not share a game folder at the same time
(MV/MZ save inside it).

