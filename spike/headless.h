#pragma once
// Runs an MV/MZ game headless (stub browser, null WebGL) through the scripted scenario in
// <harness_dir>/scenario.js and logs per-phase JS frame times. Returns 0 if the scenario finished.
#include "js/mvmz_js.h"

int headless_run(const char *game_dir, const char *harness_dir, int max_frames);
// Optional: compile every program the game links with the real GL (time excluded from frames).
void headless_set_program_check(int (*fn)(const char *vs, const char *fs));

// Optional: render with the real WebGL binding instead of the null context (spike/render.c).
typedef struct {
    int (*init)(mjs_ctx *ctx, mjs_val host);   // WebGL classes, __host.decodeImage, __host.glStats
    double (*present)(void);                     // show the frame (blit + swap); returns ms
    void (*shot)(const char *path);              // PNG of the current frame
    const char *shot_dir;                        // NULL: no screenshots
} HeadlessRenderer;
void headless_set_renderer(const HeadlessRenderer *r);   // NULL = null WebGL again
// Added to screenshot names (<game>-<tag>-NN-<phase>.png) so extra passes keep their own; NULL = none.
void headless_set_shot_tag(const char *tag);
