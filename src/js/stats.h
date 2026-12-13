#pragma once
// Frame statistics and performance counters, logged as STATS lines every few seconds (PS4: to
// klog, always on; PC: --stats SEC). Per interval:
//   STATS  frame times (start to start, so vsync waits count), JS time (tasks + animation frames),
//          present time (blit + swap)
//   STATS  GPU uploads per frame (texture and buffer bytes, mean and largest frame), Canvas 2D
//          text time per frame, image decodes
//   STATS  JS collections (automatic: count, total, longest pause), JS heap now
//   STATS  sound decodes (worker threads: count, total, longest), streamed decoding (audio thread),
//          audio render per device call (mean, longest, against the time of audio it made; late
//          = longer than that, which is heard as a gap)

// interval_s 0 = off.
void mvmz_stats_init(double interval_s);
// Once per frame, after present: when the frame started, its JS and present time (ms).
void mvmz_stats_frame(double frame_start_ms, double js_ms, double present_ms);
// 1 when the next mvmz_stats_frame() will log: the caller may then say what is on screen
// (MV/MZ: scene, map, player position, events), appended to the first STATS line.
int mvmz_stats_due(void);
void mvmz_stats_set_where(const char *where);
// One automatic JS collection of ms (ms < 0: none, only the heap size), heap = MB allocated now.
void mvmz_stats_gc(double ms, double heap_mb);
// Set by the platform: logs its memory line with the other STATS lines (PS4: memstat.c).
extern void (*mvmz_stats_mem_hook)(void);
