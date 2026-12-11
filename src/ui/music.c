// Generated ambient background music (see music.h). Everything runs per sample on the audio
// thread; the cost is a few percent of one core.
#include "ui/music.h"

#include <math.h>
#include <string.h>

#define RATE 48000.0f
#define TAU 6.28318530718f
#define BEAT (60.0f / 70.0f)       // 70 BPM
#define CHORD_BEATS 16             // four bars per chord
#define NPAD 4                     // pad notes per chord
#define NBELL 8

// ------------------------------------------------------------------ harmony
typedef struct {
    int bass;
    int pad[NPAD];
} Chord;
// Dmaj9 - Bm11 - Gmaj7(#11) - A6sus(9): MIDI notes
static const Chord k_chords[4] = {
    {38, {57, 61, 64, 66}},
    {35, {54, 57, 62, 64}},
    {31, {54, 59, 61, 62}},
    {33, {57, 59, 62, 64}},
};
static const int k_penta[] = {62, 64, 66, 69, 71, 74, 76, 78, 81, 83, 86};   // D major pentatonic, D4..D6
#define NPENTA (int)(sizeof k_penta / sizeof k_penta[0])

static float mtof(float m)
{
    return 440.0f * powf(2.0f, (m - 69.0f) / 12.0f);
}

// ------------------------------------------------------------------ state
static unsigned g_rng = 0x9E3779B9u;
static float frand(void)   // 0..1
{
    g_rng ^= g_rng << 13;
    g_rng ^= g_rng >> 17;
    g_rng ^= g_rng << 5;
    return (g_rng >> 8) / 16777216.0f;
}

typedef struct {
    float ph[2], inc[2];   // two detuned saws
    float env, target, pan;
} PadVoice;

typedef struct {
    float ph, mph, inc, minc, env, idx, pan, amp;
    int on;
} Bell;

static PadVoice g_pad[2][NPAD];   // two sets: the sounding chord and the one fading out
static int g_cur;                  // which set is the current chord
static float g_bass_ph, g_bass_inc, g_bass_env, g_bass_target, g_bass_inc_next;
static Bell g_bell[NBELL];
static double g_t;                 // seconds since init
static long long g_n;              // samples since init
static int g_chord = -1;
static long long g_next_step;      // sample of the next eighth note
static int g_bell_pos = 4;
static float g_lp1[2], g_lp2[2];   // pad filter state per channel
static float g_gain, g_gain_target = 1, g_gain_step;

// echo (dotted eighth, ping-pong)
#define ECHO_LEN 36000
static float g_echo[2][ECHO_LEN];
static int g_echo_pos;

// small Freeverb: 4 combs + 2 allpasses per channel
static const int k_comb[4] = {1215, 1293, 1390, 1476};
static const int k_ap[2] = {605, 480};
#define SPREAD 25
static float g_comb_buf[2][4][1500 + SPREAD];
static int g_comb_pos[2][4];
static float g_comb_lp[2][4];
static float g_ap_buf[2][2][640];
static int g_ap_pos[2][2];

static void set_chord(int c)
{
    g_chord = c;
    int old = g_cur;
    g_cur ^= 1;
    for (int i = 0; i < NPAD; i++) {
        g_pad[old][i].target = 0;   // fades out
        PadVoice *v = &g_pad[g_cur][i];
        float f = mtof((float)k_chords[c].pad[i]);
        float det = powf(2.0f, (7.0f + 3.0f * frand()) / 1200.0f);
        v->inc[0] = f * det / RATE;
        v->inc[1] = f / det / RATE;
        v->ph[0] = frand();
        v->ph[1] = frand();
        v->env = 0;
        v->target = 1;
        v->pan = -0.6f + 1.2f * (i / (float)(NPAD - 1));
    }
    g_bass_inc_next = mtof((float)k_chords[c].bass) / RATE;
    g_bass_target = 0;   // dip, then the new root
}

void ui_music_init(unsigned seed)
{
    memset(g_pad, 0, sizeof g_pad);
    memset(g_bell, 0, sizeof g_bell);
    memset(g_echo, 0, sizeof g_echo);
    memset(g_comb_buf, 0, sizeof g_comb_buf);
    memset(g_comb_pos, 0, sizeof g_comb_pos);
    memset(g_comb_lp, 0, sizeof g_comb_lp);
    memset(g_ap_buf, 0, sizeof g_ap_buf);
    memset(g_ap_pos, 0, sizeof g_ap_pos);
    memset(g_lp1, 0, sizeof g_lp1);
    memset(g_lp2, 0, sizeof g_lp2);
    g_rng = seed ? seed : 0x9E3779B9u;
    g_t = 0;
    g_n = 0;
    g_chord = -1;
    g_next_step = (long long)(RATE * BEAT * 4);   // bells start after a bar
    g_bell_pos = 4;
    g_bass_ph = 0;
    g_bass_env = 0;
    g_bass_inc = g_bass_inc_next = 0;
    g_echo_pos = 0;
    g_gain = 0;
    ui_music_fade(1, 3);
}

void ui_music_fade(float gain, float seconds)
{
    g_gain_target = gain;
    float n = seconds * RATE;
    g_gain_step = n > 1 ? fabsf(gain - g_gain) / n : 1;
}

float ui_music_gain(void)
{
    return g_gain;
}

static float saw(float ph, float inc)   // polyBLEP band-limited saw, ph in [0,1)
{
    float v = 2 * ph - 1;
    if (ph < inc) {
        float t = ph / inc;
        v -= t + t - t * t - 1;
    } else if (ph > 1 - inc) {
        float t = (ph - 1) / inc;
        v -= t * t + t + t + 1;
    }
    return v;
}

static void bell_note(void)
{
    // a random walk over the pentatonic scale, mostly steps, sometimes a rest
    if (frand() < 0.42f)
        return;
    int step = (int)(frand() * 5) - 2;
    if (step == 0)
        step = frand() < 0.5f ? -1 : 1;
    g_bell_pos += step;
    if (g_bell_pos < 0)
        g_bell_pos = 1;
    if (g_bell_pos >= NPENTA)
        g_bell_pos = NPENTA - 2;
    Bell *b = &g_bell[0];   // a free voice, else the quietest
    for (int i = 0; i < NBELL; i++) {
        if (!g_bell[i].on) {
            b = &g_bell[i];
            break;
        }
        if (g_bell[i].env < b->env)
            b = &g_bell[i];
    }
    float f = mtof((float)k_penta[g_bell_pos]);
    b->inc = f / RATE;
    b->minc = f * 3.5f / RATE;   // inharmonic ratio: bell
    b->ph = b->mph = 0;
    b->env = 1;
    b->idx = 2.2f;
    b->pan = frand() * 1.2f - 0.6f;
    b->amp = 0.10f + 0.06f * frand();
    b->on = 1;
}

static float comb(int ch, int k, float in)
{
    int len = k_comb[k] + (ch ? SPREAD : 0);
    float *buf = g_comb_buf[ch][k];
    int p = g_comb_pos[ch][k];
    float out = buf[p];
    g_comb_lp[ch][k] = out * 0.7f + g_comb_lp[ch][k] * 0.3f;   // damping
    buf[p] = in + g_comb_lp[ch][k] * 0.84f;
    g_comb_pos[ch][k] = p + 1 >= len ? 0 : p + 1;
    return out;
}

static float allpass(int ch, int k, float in)
{
    int len = k_ap[k] + (ch ? SPREAD : 0);
    float *buf = g_ap_buf[ch][k];
    int p = g_ap_pos[ch][k];
    float b = buf[p];
    buf[p] = in + b * 0.5f;
    g_ap_pos[ch][k] = p + 1 >= len ? 0 : p + 1;
    return b - in;
}

void ui_music_render(float *out, int frames)
{
    const long long chord_len = (long long)(RATE * BEAT * CHORD_BEATS);
    const long long eighth = (long long)(RATE * BEAT / 2);
    const float pad_att = 1.0f / (2.5f * RATE), pad_rel = 1.0f / (4.0f * RATE);
    const float bell_dec = expf(-1.0f / (1.6f * RATE)), idx_dec = expf(-1.0f / (0.25f * RATE));
    const int echo_d = (int)(RATE * BEAT * 0.75f);
    for (int i = 0; i < frames; i++, g_n++) {
        if (g_n % chord_len == 0)
            set_chord((int)((g_n / chord_len) % 4));
        if (g_n >= g_next_step) {
            g_next_step += eighth;
            bell_note();
        }
        // pads
        float cut = 900 + 450 * sinf((float)g_t * TAU * 0.031f) + 250 * sinf((float)g_t * TAU * 0.011f);
        float a = 1 - expf(-TAU * cut / RATE);
        float L = 0, R = 0;
        for (int s = 0; s < 2; s++)
            for (int k = 0; k < NPAD; k++) {
                PadVoice *v = &g_pad[s][k];
                if (v->env <= 0 && v->target <= 0)
                    continue;
                if (v->env < v->target)
                    v->env = fminf(v->target, v->env + pad_att);
                else if (v->env > v->target)
                    v->env = fmaxf(v->target, v->env - pad_rel);
                float o = 0;
                for (int j = 0; j < 2; j++) {
                    o += saw(v->ph[j], v->inc[j]);
                    v->ph[j] += v->inc[j];
                    if (v->ph[j] >= 1)
                        v->ph[j] -= 1;
                }
                float e = v->env * v->env * (3 - 2 * v->env);   // smooth
                o *= 0.045f * e;
                L += o * (1 - v->pan) * 0.5f;
                R += o * (1 + v->pan) * 0.5f;
            }
        // two one-pole stages: a soft 12 dB/oct low-pass
        g_lp1[0] += a * (L - g_lp1[0]);
        g_lp2[0] += a * (g_lp1[0] - g_lp2[0]);
        g_lp1[1] += a * (R - g_lp1[1]);
        g_lp2[1] += a * (g_lp1[1] - g_lp2[1]);
        L = g_lp2[0];
        R = g_lp2[1];
        // sub bass: a sine that dips and comes back on each chord change
        if (g_bass_env <= 0.001f && g_bass_target == 0) {
            g_bass_inc = g_bass_inc_next;
            g_bass_target = 1;
        }
        g_bass_env += (g_bass_target - g_bass_env) * (g_bass_target > g_bass_env ? 0.00004f : 0.0004f);
        float bass = sinf(g_bass_ph * TAU) * 0.10f * g_bass_env;
        g_bass_ph += g_bass_inc;
        if (g_bass_ph >= 1)
            g_bass_ph -= 1;
        L += bass;
        R += bass;
        // bells
        float bl = 0, br = 0;
        for (int k = 0; k < NBELL; k++) {
            Bell *b = &g_bell[k];
            if (!b->on)
                continue;
            float m = sinf(b->mph * TAU) * b->idx;
            float o = sinf(b->ph * TAU + m) * b->env * b->amp;
            b->ph += b->inc;
            if (b->ph >= 1)
                b->ph -= 1;
            b->mph += b->minc;
            if (b->mph >= 1)
                b->mph -= 1;
            b->env *= bell_dec;
            b->idx *= idx_dec;
            if (b->env < 0.0005f)
                b->on = 0;
            bl += o * (1 - b->pan) * 0.5f;
            br += o * (1 + b->pan) * 0.5f;
        }
        // ping-pong echo on the bells
        int rp = g_echo_pos - echo_d;
        if (rp < 0)
            rp += ECHO_LEN;
        float el = g_echo[0][rp], er = g_echo[1][rp];
        g_echo[0][g_echo_pos] = br + er * 0.38f;   // crossed: ping-pong
        g_echo[1][g_echo_pos] = bl + el * 0.38f;
        g_echo_pos = g_echo_pos + 1 >= ECHO_LEN ? 0 : g_echo_pos + 1;
        bl += el * 0.5f;
        br += er * 0.5f;
        L += bl;
        R += br;
        // reverb
        float in = (L + R) * 0.12f;
        float wl = 0, wr = 0;
        for (int k = 0; k < 4; k++) {
            wl += comb(0, k, in);
            wr += comb(1, k, in);
        }
        for (int k = 0; k < 2; k++) {
            wl = allpass(0, k, wl);
            wr = allpass(1, k, wr);
        }
        L = L * 0.8f + wl * 0.55f;
        R = R * 0.8f + wr * 0.55f;
        // fade
        if (g_gain < g_gain_target)
            g_gain = fminf(g_gain_target, g_gain + g_gain_step);
        else if (g_gain > g_gain_target)
            g_gain = fmaxf(g_gain_target, g_gain - g_gain_step);
        out[2 * i] += L * g_gain;
        out[2 * i + 1] += R * g_gain;
        g_t += 1.0 / RATE;
    }
}
