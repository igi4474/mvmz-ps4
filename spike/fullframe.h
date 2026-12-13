#pragma once
// Full frame of a 30 fps game (docs/JSC-STUDY.md §14): two game updates + render + present.
// The headless hosts (QuickJS: headless.c, JSC: jsc/jsc_headless.c) call fullframe_host() after
// each frame with the frame's time (tasks + the animation frame: one update and the render) and
// its present; mz-bench reports each measured frame's update and render (benchFrame host function,
// spike/headless/bench-adapter.js) during the next one. Full frame = frame + one more update +
// present. One line per bench phase: FULLFRAME <phase> ... over the measured frames
// (fullframe_flush at the end). mz-bench also reports its warm-up frames (measured = 0): the
// SLOWFRAMES line splits the phase's frames over 33.3 ms into its first 10 s of game time (a 30 fps
// game: a frame lasts max(full frame, 33.3 ms)) and the rest, with the rest's rate per minute.
//
// SPDX-License-Identifier: GPL-3.0-or-later
void fullframe_reset(void);
void fullframe_host(double frame_ms, double present_ms);
// returns 1 at the first measured frame of a phase (the hosts take a screenshot there)
int fullframe_bench(const char *phase, double update_ms, double render_ms, int measured);
void fullframe_flush(void);
