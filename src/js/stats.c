// Frame statistics and counters (see stats.h).
#include "js/stats.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio/mixer.h"
#include "canvas/c2d.h"
#include "host/clock.h"
#include "host/log.h"
#include "media/image.h"
#include "webgl/webgl.h"

#define MAX_FRAMES 4096

typedef struct {
    double sum, max;
} Acc;

void (*mvmz_stats_mem_hook)(void);

static void acc(Acc *a, double v)
{
    a->sum += v;
    if (v > a->max)
        a->max = v;
}

static double g_interval_ms;
static double g_t0;            // start of the interval
static double g_last_start;    // previous frame's start
static double g_frame_ms[MAX_FRAMES];
static int g_n;
static Acc g_js, g_present, g_tex, g_buf, g_text;
// counters at the last frame / at the start of the interval
static uint64_t g_tex_last, g_buf_last;
static double g_text_last;
static int g_text_calls0, g_img0;
static double g_img_ms0;
static MvmzAudioStats g_a0;
static char g_where[160];      // what was on screen (mvmz_stats_set_where)
static int g_gc_n;             // automatic JS collections in the interval (mvmz_stats_gc)
static double g_gc_ms, g_gc_max, g_gc_heap_mb;

void mvmz_stats_init(double interval_s)
{
    g_interval_ms = interval_s > 0 ? interval_s * 1000 : 0;
    g_t0 = g_last_start = 0;
    g_n = 0;
}

static int cmp_double(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y;
}

void mvmz_stats_gc(double ms, double heap_mb)
{
    if (ms >= 0) {
        g_gc_n++;
        g_gc_ms += ms;
        if (ms > g_gc_max)
            g_gc_max = ms;
    }
    g_gc_heap_mb = heap_mb;
}

static void reset_interval(double now)
{
    g_t0 = now;
    g_gc_n = 0;
    g_gc_ms = g_gc_max = 0;
    g_n = 0;
    memset(&g_js, 0, sizeof g_js);
    memset(&g_present, 0, sizeof g_present);
    memset(&g_tex, 0, sizeof g_tex);
    memset(&g_buf, 0, sizeof g_buf);
    memset(&g_text, 0, sizeof g_text);
    g_text_calls0 = mvmz_c2d_stats.text_calls;
    g_img0 = mvmz_image_stats.decoded;
    g_img_ms0 = mvmz_image_stats.decode_ms;
    mvmz_audio_stats_snapshot(&g_a0);
}

static void report(double now)
{
    double secs = (now - g_t0) / 1000;
    int n = g_n;
    if (n > 0) {
        double sum = 0;
        int over16 = 0, over33 = 0;
        for (int i = 0; i < n; i++) {
            sum += g_frame_ms[i];
            over16 += g_frame_ms[i] > 1000.0 / 60 + 0.5;
            over33 += g_frame_ms[i] > 2000.0 / 60 + 0.5;
        }
        qsort(g_frame_ms, (size_t)n, sizeof(double), cmp_double);
        mvmz_log("STATS %.1f s, %d frames (%.1f fps): frame ms mean %.2f p50 %.2f p99 %.2f max %.2f, >16.7 %d >33.3 %d"
                 " | js mean %.2f max %.2f | present mean %.2f max %.2f%s%s",
                 secs, n, n / secs, sum / n, g_frame_ms[(n - 1) / 2], g_frame_ms[(int)((n - 1) * 0.99)], g_frame_ms[n - 1],
                 over16, over33, g_js.sum / n, g_js.max, g_present.sum / n, g_present.max, g_where[0] ? " | " : "", g_where);
        mvmz_log("STATS upload/frame: textures mean %.0f KB max %.0f KB, buffers mean %.0f KB max %.0f KB"
                 " | text mean %.2f ms max %.2f ms, %.1f calls/frame | images decoded %d (%.0f ms)"
                 " | textures live %.1f MB in %u%s",
                 g_tex.sum / n / 1024, g_tex.max / 1024, g_buf.sum / n / 1024, g_buf.max / 1024, g_text.sum / n, g_text.max,
                 (double)(mvmz_c2d_stats.text_calls - g_text_calls0) / n, mvmz_image_stats.decoded - g_img0,
                 mvmz_image_stats.decode_ms - g_img_ms0, mvmz_webgl_stats.tex_live / 1048576.0,
                 mvmz_webgl_stats.tex_live_n, mvmz_webgl_stats.tex_oom ? " (GL out of memory seen)" : "");
    }
    if (mvmz_stats_mem_hook)
        mvmz_stats_mem_hook();
    if (n > 0)
        mvmz_log("STATS js gc: %d automatic (%.1f ms, longest %.1f ms), heap now %.1f MB", g_gc_n, g_gc_ms, g_gc_max,
                 g_gc_heap_mb);
    MvmzAudioStats a;
    mvmz_audio_stats_snapshot(&a);
    int calls = a.render_calls - g_a0.render_calls;
    double rms = a.render_ms - g_a0.render_ms;
    double frames_per_call = calls > 0 ? (double)(a.frames - g_a0.frames) / calls : 0;
    static int limited0;
    mvmz_log("STATS sound decode: %d (%.1f ms, longest %.1f ms), streamed %.1f ms | audio render: %d calls, mean %.3f ms"
             " max %.2f ms for %.2f ms of audio, late %d | output peak %.2f, limiter %d frames, clipped %lld samples",
             a.decodes - g_a0.decodes, a.decode_ms - g_a0.decode_ms, a.decode_max_ms, a.stream_ms - g_a0.stream_ms, calls,
             calls > 0 ? rms / calls : 0, a.render_max_ms, frames_per_call * 1000 / MVMZ_AUDIO_RATE, a.render_late - g_a0.render_late,
             mvmz_audio_take_stats_peak(), mvmz_audio_limited - limited0, (long long)(a.clipped - g_a0.clipped));
    limited0 = mvmz_audio_limited;
    reset_interval(now);
}

int mvmz_stats_due(void)
{
    return g_interval_ms && g_t0 && mvmz_mono_ms() - g_t0 >= g_interval_ms;
}

void mvmz_stats_set_where(const char *where)
{
    snprintf(g_where, sizeof g_where, "%s", where ? where : "");
}

void mvmz_stats_frame(double frame_start_ms, double js_ms, double present_ms)
{
    if (!g_interval_ms)
        return;
    if (!g_t0) {   // first frame: the interval starts here
        reset_interval(frame_start_ms);
        g_last_start = frame_start_ms;
        g_tex_last = mvmz_webgl_stats.tex_bytes;
        g_buf_last = mvmz_webgl_stats.buf_bytes;
        g_text_last = mvmz_c2d_stats.text_ms;
        return;
    }
    if (g_n < MAX_FRAMES)
        g_frame_ms[g_n++] = frame_start_ms - g_last_start;
    g_last_start = frame_start_ms;
    acc(&g_js, js_ms);
    acc(&g_present, present_ms);
    acc(&g_tex, (double)(mvmz_webgl_stats.tex_bytes - g_tex_last));
    acc(&g_buf, (double)(mvmz_webgl_stats.buf_bytes - g_buf_last));
    acc(&g_text, mvmz_c2d_stats.text_ms - g_text_last);
    g_tex_last = mvmz_webgl_stats.tex_bytes;
    g_buf_last = mvmz_webgl_stats.buf_bytes;
    g_text_last = mvmz_c2d_stats.text_ms;
    double now = mvmz_mono_ms();
    if (now - g_t0 >= g_interval_ms)
        report(now);
}
