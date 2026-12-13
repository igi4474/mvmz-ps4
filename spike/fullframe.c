// Full frame of a 30 fps game: see fullframe.h.
//
// SPDX-License-Identifier: GPL-3.0-or-later
#include "spike/fullframe.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "host/log.h"

#define BUDGET_MS 28.0   // the milestone 2 checkpoint (margin under 33.3 ms)
#define FRAME_MS (1000.0 / 30)
#define EARLY_MS 10000.0 // "the first ~10 s of each phase"
#define LIST_MAX 24      // slow frames after the first 10 s listed one by one

static char g_phase[64];
static double *g_full;
static int g_n, g_cap;
static double g_sum_u, g_sum_r, g_sum_p, g_sum_o;
static double g_last_frame = -1, g_last_present;
// the whole phase, warm-up included: game time, frames and slow frames before/after EARLY_MS
static double g_game_ms;
static int g_all, g_early_n, g_early_slow, g_late_n, g_late_slow, g_listed;
static char g_list[LIST_MAX * 40];
static int g_seen_measured;

static void split_reset(void)
{
    g_game_ms = 0;
    g_all = g_early_n = g_early_slow = g_late_n = g_late_slow = g_listed = 0;
    g_list[0] = 0;
    g_seen_measured = 0;
}

void fullframe_reset(void)
{
    g_phase[0] = 0;
    split_reset();
    g_n = 0;
    g_sum_u = g_sum_r = g_sum_p = g_sum_o = 0;
    g_last_frame = -1;
}

void fullframe_host(double frame_ms, double present_ms)
{
    g_last_frame = frame_ms;
    g_last_present = present_ms;
}

static int cmp(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y;
}

void fullframe_flush(void)
{
    if (g_n > 0) {
        qsort(g_full, (size_t)g_n, sizeof *g_full, cmp);
        double sum = 0;
        int over_budget = 0, over33 = 0;
        for (int i = 0; i < g_n; i++) {
            sum += g_full[i];
            over_budget += g_full[i] > BUDGET_MS;
            over33 += g_full[i] > 1000.0 / 30;
        }
#define PCT(q) g_full[(int)((g_n - 1) * (q))]
        mvmz_log("FULLFRAME %-8s frames %4d  mean %6.2f  p50 %6.2f  p90 %6.2f  p99 %6.2f  max %7.2f ms"
                 "  >%.0fms %d  >33.3ms %d | per frame: update %.2f x2, render %.2f, present %.2f, other %.2f ms",
                 g_phase, g_n, sum / g_n, PCT(0.5), PCT(0.9), PCT(0.99), g_full[g_n - 1], BUDGET_MS, over_budget,
                 over33, g_sum_u / g_n, g_sum_r / g_n, g_sum_p / g_n, g_sum_o / g_n);
#undef PCT
    }
    if (g_all > 0) {
        double late_min = (g_game_ms - EARLY_MS) / 60000.0;
        mvmz_log("SLOWFRAMES %-8s >33.3ms: first %.0f s %d of %d frames | after: %d of %d frames in %.1f s = %.1f per minute%s%s",
                 g_phase, EARLY_MS / 1000, g_early_slow, g_early_n, g_late_slow, g_late_n,
                 late_min > 0 ? late_min * 60 : 0, late_min > 0 ? g_late_slow / late_min : 0,
                 g_list[0] ? " | after (frame@s ms):" : "", g_list);
    }
    split_reset();
    g_n = 0;
    g_sum_u = g_sum_r = g_sum_p = g_sum_o = 0;
}

int fullframe_bench(const char *phase, double u, double r, int measured)
{
    if (g_last_frame < 0)
        return 0;
    int first = 0;
    if (strcmp(phase, g_phase)) {
        fullframe_flush();
        snprintf(g_phase, sizeof g_phase, "%s", phase);
    }
    double full = g_last_frame + u + g_last_present;
    int slow = full > FRAME_MS;
    if (g_game_ms < EARLY_MS) {
        g_early_n++;
        g_early_slow += slow;
    } else {
        g_late_n++;
        g_late_slow += slow;
        if (slow && g_listed < LIST_MAX) {
            size_t l = strlen(g_list);
            snprintf(g_list + l, sizeof g_list - l, " %d@%.1f %.0f", g_all, g_game_ms / 1000, full);
            g_listed++;
        }
    }
    g_all++;
    g_game_ms += slow ? full : FRAME_MS;
    if (!measured)
        return 0;
    if (!g_seen_measured) {
        g_seen_measured = 1;
        first = 1;
    }
    if (g_n == g_cap) {
        g_cap = g_cap ? g_cap * 2 : 1024;
        g_full = realloc(g_full, sizeof *g_full * (size_t)g_cap);
    }
    double other = g_last_frame - u - r;
    g_full[g_n++] = full;
    g_sum_u += u;
    g_sum_r += r;
    g_sum_p += g_last_present;
    g_sum_o += other > 0 ? other : 0;
    return first;
}
