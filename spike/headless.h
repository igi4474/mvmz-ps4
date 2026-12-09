#pragma once
// Runs an MV/MZ game headless (stub browser, null WebGL) through the scripted scenario in
// <harness_dir>/scenario.js and logs per-phase JS frame times. Returns 0 if the scenario finished.
int headless_run(const char *game_dir, const char *harness_dir, int max_frames);
