// Tests for the mixer's Ogg Vorbis paths (src/audio/mixer.c), built with AddressSanitizer.
// fixture/audio/chained.ogg (tests/tools/make-tone.c): a chained stream, 0.25 s stereo (440 Hz left,
// 660 Hz right) then a mono link of 0.25 s at 880 Hz; 44100 Hz. Review finding 7: a later link with
// fewer channels than the first must not be read as if it had the first link's channels.
// Prints "RESULT: all N passed" on success.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "audio/mixer.h"

static int g_pass, g_fail;
static void check(const char *name, int ok)
{
    printf("%s %s\n", ok ? "ok" : "FAIL", name);
    if (ok)
        g_pass++;
    else
        g_fail++;
}

static uint8_t *read_file(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    uint8_t *b = malloc((size_t)n);
    if (b && fread(b, 1, (size_t)n, f) != (size_t)n) {
        free(b);
        b = NULL;
    }
    fclose(f);
    *len = (size_t)n;
    return b;
}

static int crossings(const float *a, int from, int to)
{
    int n = 0;
    for (int i = from + 1; i < to; i++)
        n += (a[i - 1] < 0) != (a[i] < 0);
    return n;
}

static int near(int got, int want, int tol)
{
    return got >= want - tol && got <= want + tol;
}

// The buffer's channels over the stereo part (0.05-0.15 s) and the mono part (0.30-0.40 s).
static void check_buf(const char *what, MvmzABuf *b)
{
    char name[128];
    int ch, rate;
    int64_t frames;
    mvmz_abuf_info(b, &ch, &frames, &rate);
    snprintf(name, sizeof name, "%s: 2 channels, 22050 frames at 44100 (got %d, %lld, %d)", what, ch, (long long)frames, rate);
    check(name, ch == 2 && frames == 22050 && rate == 44100);
    float *L = calloc(22050, sizeof *L), *R = calloc(22050, sizeof *R);
    check("read channels", !mvmz_abuf_read_channel(b, 0, L, 22050) && !mvmz_abuf_read_channel(b, 1, R, 22050));
    snprintf(name, sizeof name, "%s: stereo link 440/660 Hz (%d, %d crossings in 0.1 s)", what, crossings(L, 2205, 6615), crossings(R, 2205, 6615));
    check(name, near(crossings(L, 2205, 6615), 88, 2) && near(crossings(R, 2205, 6615), 132, 2));
    snprintf(name, sizeof name, "%s: mono link 880 Hz on both channels (%d, %d)", what, crossings(L, 13230, 17640), crossings(R, 13230, 17640));
    check(name, near(crossings(L, 13230, 17640), 176, 2) && near(crossings(R, 13230, 17640), 176, 2));
    float d = 0;
    for (int i = 13230; i < 17640; i++)
        d = fmaxf(d, fabsf(L[i] - R[i]));
    check("mono link duplicated exactly", d < 1e-4f);
    free(L);
    free(R);
}

// Plays b through the graph for 0.6 s; returns the largest |sample| on the right channel in the
// mono part.
static int play_buf(MvmzABuf *b)
{
    MvmzANode *dst = mvmz_anode_destination(), *s = mvmz_anode_new(AN_SOURCE, 0);
    mvmz_asrc_set_buffer(s, b);
    mvmz_anode_connect(s, dst);
    double t0 = mvmz_audio_time();
    mvmz_asrc_start(s, t0, 0, -1);
    int16_t *out = malloc(sizeof(int16_t) * 2 * 28800);
    mvmz_audio_render(out, 28800);
    int peak = 0;
    for (int i = 14400 + 1000; i < 24000 - 1000; i++)   // 0.30-0.50 s, inside the mono link
        peak = abs(out[2 * i + 1]) > peak ? abs(out[2 * i + 1]) : peak;
    free(out);
    mvmz_anode_disconnect(s, NULL);
    mvmz_anode_unref(s);
    mvmz_anode_unref(dst);
    return peak;
}

int main(int argc, char **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    const char *path = argc > 1 ? argv[1] : "tests/api/fixture/audio/chained.ogg";
    size_t len;
    uint8_t *data = read_file(path, &len);
    if (!data) {
        printf("FAIL cannot read %s\n", path);
        return 1;
    }
    MvmzABuf *whole = mvmz_abuf_from_ogg(data, len, 1e9);   // decoded at once
    MvmzABuf *streamed = mvmz_abuf_from_ogg(data, len, 0);  // decoded while playing
    check("decoded", whole && streamed);
    if (whole && streamed) {
        check_buf("decoded at once", whole);
        check_buf("streamed", streamed);
        int p1 = play_buf(whole), p2 = play_buf(streamed);
        char name[96];
        snprintf(name, sizeof name, "played: right channel carries the mono link (peaks %d, %d)", p1, p2);
        check(name, p1 > 12000 && p1 < 20000 && p2 > 12000 && p2 < 20000);
        mvmz_abuf_unref(whole);
        mvmz_abuf_unref(streamed);
    }
    // the stbvorbis substitute's decoder
    MvmzVorbis *v = mvmz_vorbis_open(data, len);
    check("vorbis_open", v != NULL);
    if (v) {
        int ch, rate;
        mvmz_vorbis_info(v, &ch, &rate);
        check("vorbis_info: 2 channels at 44100", ch == 2 && rate == 44100);
        float *L = calloc(30000, sizeof *L), *R = calloc(30000, sizeof *R), *out[2] = {L, R};
        long total = 0, n;
        while (total < 30000 && (n = mvmz_vorbis_read(v, (float *[2]){L + total, R + total}, 30000 - total > 1000 ? 1000 : 30000 - total)) > 0)
            total += n;
        (void)out;
        check("vorbis_read: 22050 frames", total == 22050);
        check("vorbis_read: mono link on both channels", near(crossings(R, 13230, 17640), 176, 2));
        free(L);
        free(R);
        mvmz_vorbis_close(v);
    }
    free(data);
    if (g_fail) {
        printf("RESULT: %d failed, %d passed\n", g_fail, g_pass);
        return 1;
    }
    printf("RESULT: all %d passed\n", g_pass);
    return 0;
}
