// The Web Audio engine. See mixer.h.
//
// Follows the Web Audio spec where MV/MZ and their plugins can hear the difference: equal-power
// panning (mono and stereo formulas, PannerNode azimuth from the position), AudioParam automation
// (set, linear and exponential ramps, setTarget), loop points, sample-accurate start/stop with
// offset and duration, channel up-mixing. Parameters are k-rate (per 128-frame block), gain ramps
// are interpolated across the block. Sources resample linearly to 48 kHz.
//
// Finished sources nobody references any more are disconnected (as a browser collects them), and
// so are the gain/panner nodes left with no inputs: MV never disconnects its per-sound nodes.
#include "audio/mixer.h"

#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <vorbis/vorbisfile.h>

#include "host/clock.h"
#include "host/log.h"

#define B MVMZ_AUDIO_BLOCK
#define RATE MVMZ_AUDIO_RATE
#define MAX_EV 32
#define MAX_PARAMS 3
#define STREAM_WIN 4096

MvmzAudioStats mvmz_audio_stats;

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static int64_t g_frame;      // context frames rendered
static uint64_t g_block;     // render serial
static double g_master = 1;
static float g_outL[B], g_outR[B];

// ------------------------------------------------------------------ output limiter
// Stereo-linked peak limiter on the final mix (after the master gain), so bursts of overlapping
// sounds (MV/MZ cursor SE on key repeat) do not clip. The output is delayed by LIM_LA frames
// (1 ms); the gain for a frame is the minimum gain any frame of its look-ahead window needs, with
// exponential release, smoothed by a box filter as long as the window, so it is down before a peak
// arrives and never above what the peak needs. Below the threshold the gain is exactly 1.
#define LIM_LA 48
#define LIM_T 0.966f   // -0.3 dBFS
static float g_limL[LIM_LA], g_limR[LIM_LA];   // delay line
static float g_lim_box[LIM_LA];                 // last LIM_LA released gains
static float g_lim_req[LIM_LA + 1];             // required gains of the window (ring)
static int g_lim_pos, g_lim_rpos;
static int g_lim_hot_req, g_lim_hot_box;        // entries below 1 (fast path when both are 0)
static float g_lim_rel = 1;
static int g_lim_init;

static void limiter_reset(void)
{
    for (int i = 0; i < LIM_LA; i++) {
        g_limL[i] = g_limR[i] = 0;
        g_lim_box[i] = 1;
    }
    for (int i = 0; i <= LIM_LA; i++)
        g_lim_req[i] = 1;
    g_lim_pos = g_lim_rpos = 0;
    g_lim_hot_req = g_lim_hot_box = 0;
    g_lim_rel = 1;
    g_lim_init = 1;
}

int mvmz_audio_limited;   // frames the limiter reduced (tests, stats)

static void limiter_block(float *L, float *R, int n)
{
    static const float rel = 0.000347f;   // 1 - exp(-1 / (60 ms * 48 kHz))
    if (!g_lim_init)
        limiter_reset();
    for (int i = 0; i < n; i++) {
        float l = L[i], r = R[i];
        float p = fmaxf(fabsf(l), fabsf(r));
        float req = p > LIM_T ? LIM_T / p : 1.0f;
        g_lim_hot_req += (req < 1) - (g_lim_req[g_lim_rpos] < 1);
        g_lim_req[g_lim_rpos] = req;
        g_lim_rpos = g_lim_rpos == LIM_LA ? 0 : g_lim_rpos + 1;
        float m = 1;
        if (g_lim_hot_req)
            for (int k = 0; k <= LIM_LA; k++)
                m = fminf(m, g_lim_req[k]);
        if (m < g_lim_rel)
            g_lim_rel = m;
        else if (g_lim_rel < 1) {
            g_lim_rel += (m - g_lim_rel) * rel;
            if (g_lim_rel > 0.999f)   // the last 0.1% (-60 dB) in one step: inaudible, and exactly 1 after ~0.4 s
                g_lim_rel = m < 1 ? m : 1;
        }
        g_lim_hot_box += (g_lim_rel < 1) - (g_lim_box[g_lim_pos] < 1);
        g_lim_box[g_lim_pos] = g_lim_rel;
        float g = 1;
        if (g_lim_hot_box) {
            double sum = 0;
            for (int k = 0; k < LIM_LA; k++)
                sum += g_lim_box[k];
            g = (float)(sum / LIM_LA);
        }
        float dl = g_limL[g_lim_pos], dr = g_limR[g_lim_pos];
        g_limL[g_lim_pos] = l;
        g_limR[g_lim_pos] = r;
        g_lim_pos = g_lim_pos + 1 == LIM_LA ? 0 : g_lim_pos + 1;
        if (g < 1)
            mvmz_audio_limited++;
        L[i] = dl * g;
        R[i] = dr * g;
    }
}
static int g_out_used = B;   // frames of g_out already handed out
static MvmzANode *g_dest;
// Started sources (each holds a reference) until they end. Sources the graph does not reach from
// the destination (never connected, or disconnected after stop()) still advance and end on
// time, as in Chrome, so their onended fires and they are released.
static MvmzANode **g_active;
static int g_nactive, g_cactive;
static int g_ended[256];
static int g_nended;
static FILE *g_wav;
static int64_t g_wav_frames;
static int g_sink_checked;

// ------------------------------------------------------------------ buffers
struct MvmzABuf {
    int refs;
    int channels, rate;
    int64_t frames;
    int16_t *pcm;          // interleaved, 1 or 2 channels
    uint8_t *ogg;          // streamed: the Ogg file
    size_t ogg_len;
};

typedef struct {
    const uint8_t *d;
    size_t n, pos;
} MemFile;

static size_t mf_read(void *ptr, size_t sz, size_t nm, void *src)
{
    MemFile *m = src;
    size_t want = sz * nm, left = m->n - m->pos;
    if (want > left)
        want = left;
    memcpy(ptr, m->d + m->pos, want);
    m->pos += want;
    return sz ? want / sz : 0;
}

static int mf_seek(void *src, ogg_int64_t off, int whence)
{
    MemFile *m = src;
    ogg_int64_t p = whence == SEEK_SET ? off : whence == SEEK_CUR ? (ogg_int64_t)m->pos + off : (ogg_int64_t)m->n + off;
    if (p < 0 || p > (ogg_int64_t)m->n)
        return -1;
    m->pos = (size_t)p;
    return 0;
}

static long mf_tell(void *src)
{
    return (long)((MemFile *)src)->pos;
}

static const ov_callbacks k_mem_cb = {mf_read, mf_seek, NULL, mf_tell};

static int16_t to16(float v)
{
    float s = v * 32767.0f;
    if (s > 32767.0f)
        return 32767;
    if (s < -32768.0f)
        return -32768;
    return (int16_t)lrintf(s);
}

static int warned_channels;

static MvmzABuf *abuf_from_ogg(const uint8_t *data, size_t len, double stream_sec);

// JS thread: one Ogg decode took mvmz_mono_ms() - t0
static void decode_done(double t0)
{
    double ms = mvmz_mono_ms() - t0;
    pthread_mutex_lock(&g_lock);
    mvmz_audio_stats.decodes++;
    mvmz_audio_stats.decode_ms += ms;
    if (ms > mvmz_audio_stats.decode_max_ms)
        mvmz_audio_stats.decode_max_ms = ms;
    pthread_mutex_unlock(&g_lock);
}

void mvmz_audio_stats_snapshot(MvmzAudioStats *out)
{
    pthread_mutex_lock(&g_lock);
    *out = mvmz_audio_stats;
    mvmz_audio_stats.decode_max_ms = 0;
    mvmz_audio_stats.render_max_ms = 0;
    pthread_mutex_unlock(&g_lock);
}

// Channel c of what ov_read_float returned for link sec. A chained file's links can have fewer
// channels than the first (stereo, then mono): its last channel stands in for the missing ones.
static const float *link_ch(OggVorbis_File *vf, int sec, float **pcm, int c)
{
    vorbis_info *vi = ov_info(vf, sec);
    int have = vi && vi->channels > 0 ? vi->channels : 1;
    return pcm[c < have ? c : have - 1];
}

MvmzABuf *mvmz_abuf_from_ogg(const uint8_t *data, size_t len, double stream_sec)
{
    double t0 = mvmz_mono_ms();
    MvmzABuf *b = abuf_from_ogg(data, len, stream_sec);
    if (b)
        decode_done(t0);
    return b;
}

static MvmzABuf *abuf_from_ogg(const uint8_t *data, size_t len, double stream_sec)
{
    MemFile mf = {data, len, 0};
    OggVorbis_File vf;
    if (len < 4 || memcmp(data, "OggS", 4) || ov_open_callbacks(&mf, &vf, NULL, 0, k_mem_cb) < 0)
        return NULL;
    vorbis_info *vi = ov_info(&vf, -1);
    ogg_int64_t total = ov_pcm_total(&vf, -1);
    if (!vi || total < 0) {
        ov_clear(&vf);
        return NULL;
    }
    MvmzABuf *b = calloc(1, sizeof *b);
    if (!b) {
        ov_clear(&vf);
        return NULL;
    }
    b->refs = 1;
    b->rate = (int)vi->rate;
    b->channels = vi->channels >= 2 ? 2 : 1;
    if (vi->channels > 2 && !warned_channels) {   // a benign race between workers: logged twice at worst
        warned_channels = 1;
        mvmz_log("audio: %d-channel Ogg: the first two channels are played", vi->channels);
    }
    b->frames = total;
    if ((double)total / b->rate > stream_sec) {
        b->ogg = malloc(len);
        if (!b->ogg) {
            free(b);
            ov_clear(&vf);
            return NULL;
        }
        memcpy(b->ogg, data, len);
        b->ogg_len = len;
    } else {
        b->pcm = malloc((size_t)total * b->channels * sizeof(int16_t) + 4);
        if (!b->pcm) {
            free(b);
            ov_clear(&vf);
            return NULL;
        }
        int64_t got = 0;
        int sec;
        while (got < total) {
            float **pcm;
            long n = ov_read_float(&vf, &pcm, (int)(total - got > 4096 ? 4096 : total - got), &sec);
            if (n == OV_HOLE)
                continue;
            if (n <= 0)
                break;
            for (int c = 0; c < b->channels; c++) {
                const float *src = link_ch(&vf, sec, pcm, c);
                for (long i = 0; i < n; i++)
                    b->pcm[(got + i) * b->channels + c] = to16(src[i]);
            }
            got += n;
        }
        b->frames = got;
    }
    ov_clear(&vf);
    pthread_mutex_lock(&g_lock);   // workers decode too
    mvmz_audio_stats.pcm_bytes += b->ogg ? b->ogg_len : (size_t)b->frames * b->channels * 2;
    mvmz_audio_stats.buffers++;
    pthread_mutex_unlock(&g_lock);
    return b;
}

MvmzABuf *mvmz_abuf_from_float(const float *const *ch, int channels, int64_t frames, int rate)
{
    if (channels < 1 || frames < 0 || rate < 1)
        return NULL;
    MvmzABuf *b = calloc(1, sizeof *b);
    if (!b)
        return NULL;
    b->refs = 1;
    b->rate = rate;
    b->channels = channels >= 2 ? 2 : 1;
    b->frames = frames;
    b->pcm = malloc((size_t)frames * b->channels * sizeof(int16_t) + 4);
    if (!b->pcm) {
        free(b);
        return NULL;
    }
    for (int64_t i = 0; i < frames; i++)
        for (int c = 0; c < b->channels; c++)
            b->pcm[i * b->channels + c] = to16(ch[c][i]);
    pthread_mutex_lock(&g_lock);
    mvmz_audio_stats.buffers++;
    mvmz_audio_stats.pcm_bytes += (size_t)frames * b->channels * 2;
    pthread_mutex_unlock(&g_lock);
    return b;
}

size_t mvmz_abuf_bytes(const MvmzABuf *b)
{
    return b->pcm ? (size_t)b->frames * b->channels * 2 : b->ogg_len;
}

void mvmz_abuf_info(const MvmzABuf *b, int *channels, int64_t *frames, int *rate)
{
    *channels = b->channels;
    *frames = b->frames;
    *rate = b->rate;
}

int mvmz_abuf_read_channel(MvmzABuf *b, int c, float *out, int64_t frames)
{
    if (c < 0 || c >= b->channels)
        return -1;
    if (frames > b->frames)
        frames = b->frames;
    if (b->pcm) {
        for (int64_t i = 0; i < frames; i++)
            out[i] = b->pcm[i * b->channels + c] / 32768.0f;
        return 0;
    }
    double t0 = mvmz_mono_ms();
    MemFile mf = {b->ogg, b->ogg_len, 0};
    OggVorbis_File vf;
    if (ov_open_callbacks(&mf, &vf, NULL, 0, k_mem_cb) < 0)
        return -1;
    int64_t got = 0;
    int sec;
    while (got < frames) {
        float **pcm;
        long n = ov_read_float(&vf, &pcm, 4096, &sec);
        if (n == OV_HOLE)
            continue;
        if (n <= 0)
            break;
        if (got + n > frames)
            n = (long)(frames - got);
        memcpy(out + got, link_ch(&vf, sec, pcm, c), n * sizeof(float));
        got += n;
    }
    ov_clear(&vf);
    if (got < frames)
        memset(out + got, 0, (frames - got) * sizeof(float));
    decode_done(t0);
    return 0;
}

struct MvmzVorbis {
    OggVorbis_File vf;
    MemFile mf;
    uint8_t *data;
    int channels, rate;
};

MvmzVorbis *mvmz_vorbis_open(const uint8_t *data, size_t len)
{
    if (len < 4 || memcmp(data, "OggS", 4))
        return NULL;
    MvmzVorbis *v = calloc(1, sizeof *v);
    if (!v)
        return NULL;
    v->data = malloc(len);
    if (!v->data) {
        free(v);
        return NULL;
    }
    memcpy(v->data, data, len);
    v->mf.d = v->data;
    v->mf.n = len;
    if (ov_open_callbacks(&v->mf, &v->vf, NULL, 0, k_mem_cb) < 0) {
        free(v->data);
        free(v);
        return NULL;
    }
    vorbis_info *vi = ov_info(&v->vf, -1);
    v->channels = vi ? vi->channels : 1;
    v->rate = vi ? (int)vi->rate : 44100;
    return v;
}

void mvmz_vorbis_info(const MvmzVorbis *v, int *channels, int *rate)
{
    *channels = v->channels;
    *rate = v->rate;
}

long mvmz_vorbis_read(MvmzVorbis *v, float **out, long max)
{
    double t0 = mvmz_mono_ms();
    long got = 0;
    int sec;
    while (got < max) {
        float **pcm;
        long n = ov_read_float(&v->vf, &pcm, (int)(max - got > 4096 ? 4096 : max - got), &sec);
        if (n == OV_HOLE)
            continue;
        if (n <= 0)
            break;
        for (int c = 0; c < v->channels; c++)
            memcpy(out[c] + got, link_ch(&v->vf, sec, pcm, c), n * sizeof(float));
        got += n;
    }
    decode_done(t0);
    return got;
}

void mvmz_vorbis_close(MvmzVorbis *v)
{
    if (!v)
        return;
    ov_clear(&v->vf);
    free(v->data);
    free(v);
}

void mvmz_abuf_ref(MvmzABuf *b)
{
    pthread_mutex_lock(&g_lock);
    b->refs++;
    pthread_mutex_unlock(&g_lock);
}

static void abuf_unref_locked(MvmzABuf *b)
{
    if (!b || --b->refs > 0)
        return;
    mvmz_audio_stats.buffers--;
    mvmz_audio_stats.pcm_bytes -= b->pcm ? (size_t)b->frames * b->channels * 2 : b->ogg_len;
    free(b->pcm);
    free(b->ogg);
    free(b);
}

void mvmz_abuf_unref(MvmzABuf *b)
{
    pthread_mutex_lock(&g_lock);
    abuf_unref_locked(b);
    pthread_mutex_unlock(&g_lock);
}

// ------------------------------------------------------------------ nodes
typedef struct {
    int type;
    double t, v, tc;
} AEv;

typedef struct {
    double base;
    AEv ev[MAX_EV];
    int nev;
} AParam;

enum { S_IDLE, S_SCHEDULED, S_ENDED };

struct MvmzANode {
    int type, refs, js_id, js_dropped;
    MvmzANode **ins;
    int nins, cins;
    MvmzANode **outs;   // weak
    int nouts, couts;
    AParam p[MAX_PARAMS];
    uint64_t serial;
    int ch;             // channels of the block output
    float L[B], R[B];
    // source
    MvmzABuf *buf;
    int state, loop, started;
    double loop_start, loop_end;
    int64_t start_frame, stop_frame;
    double offset, duration;   // seconds
    double pos, played;        // buffer frames
    // streamed buffer decoding
    OggVorbis_File *vf;
    MemFile mf;
    float *win;                // interleaved window
    int64_t win_start;
    int win_len;
    int64_t vf_next;           // frame the decoder reads next
};

static int arr_add(MvmzANode ***a, int *n, int *cap, MvmzANode *x)
{
    if (*n == *cap) {
        int nc = *cap ? *cap * 2 : 4;
        MvmzANode **na = realloc(*a, sizeof *na * nc);
        if (!na)
            return -1;
        *a = na;
        *cap = nc;
    }
    (*a)[(*n)++] = x;
    return 0;
}

static int arr_remove(MvmzANode **a, int *n, MvmzANode *x)
{
    for (int i = 0; i < *n; i++)
        if (a[i] == x) {
            memmove(a + i, a + i + 1, sizeof *a * (*n - i - 1));
            (*n)--;
            return 1;
        }
    return 0;
}

static void stream_close(MvmzANode *n)
{
    if (n->vf) {
        ov_clear(n->vf);
        free(n->vf);
        n->vf = NULL;
    }
    free(n->win);
    n->win = NULL;
    n->win_len = 0;
}

static void node_unref_locked(MvmzANode *n);

static void node_free_locked(MvmzANode *n)
{
    for (int i = 0; i < n->nins; i++) {
        arr_remove(n->ins[i]->outs, &n->ins[i]->nouts, n);
        node_unref_locked(n->ins[i]);
    }
    free(n->ins);
    free(n->outs);
    stream_close(n);
    abuf_unref_locked(n->buf);
    mvmz_audio_stats.nodes--;
    free(n);
}

static void node_unref_locked(MvmzANode *n)
{
    if (n && --n->refs <= 0)
        node_free_locked(n);
}

static void param_init(AParam *p, double v)
{
    p->base = v;
    p->nev = 0;
}

MvmzANode *mvmz_anode_new(int type, int js_id)
{
    MvmzANode *n = calloc(1, sizeof *n);
    if (!n)
        return NULL;
    n->type = type;
    n->refs = 1;
    n->js_id = js_id;
    n->stop_frame = -1;
    n->duration = -1;
    n->ch = 1;
    switch (type) {
    case AN_SOURCE:
        param_init(&n->p[0], 1);
        param_init(&n->p[1], 0);
        break;
    case AN_GAIN:
        param_init(&n->p[0], 1);
        break;
    default:
        break;
    }
    pthread_mutex_lock(&g_lock);
    mvmz_audio_stats.nodes++;
    pthread_mutex_unlock(&g_lock);
    return n;
}

MvmzANode *mvmz_anode_destination(void)
{
    pthread_mutex_lock(&g_lock);
    if (!g_dest) {
        pthread_mutex_unlock(&g_lock);
        MvmzANode *d = mvmz_anode_new(AN_DEST, 0);
        pthread_mutex_lock(&g_lock);
        if (!g_dest)
            g_dest = d;   // the context keeps this reference forever
        else
            node_unref_locked(d);
    }
    g_dest->refs++;
    MvmzANode *d = g_dest;
    pthread_mutex_unlock(&g_lock);
    return d;
}

void mvmz_anode_unref(MvmzANode *n)
{
    pthread_mutex_lock(&g_lock);
    n->js_dropped = 1;
    node_unref_locked(n);
    pthread_mutex_unlock(&g_lock);
}

void mvmz_anode_connect(MvmzANode *from, MvmzANode *to)
{
    pthread_mutex_lock(&g_lock);
    int dup = 0;
    for (int i = 0; i < to->nins; i++)
        dup |= to->ins[i] == from;
    if (!dup && from != to && !arr_add(&to->ins, &to->nins, &to->cins, from)) {
        from->refs++;
        arr_add(&from->outs, &from->nouts, &from->couts, to);
    }
    pthread_mutex_unlock(&g_lock);
}

void mvmz_anode_disconnect(MvmzANode *from, MvmzANode *to)
{
    pthread_mutex_lock(&g_lock);
    if (to) {
        if (arr_remove(to->ins, &to->nins, from)) {
            arr_remove(from->outs, &from->nouts, to);
            node_unref_locked(from);
        }
    } else {
        from->refs++;   // keep it while its last connections go
        while (from->nouts) {
            MvmzANode *t = from->outs[--from->nouts];
            if (arr_remove(t->ins, &t->nins, from))
                node_unref_locked(from);
        }
        node_unref_locked(from);
    }
    pthread_mutex_unlock(&g_lock);
}

// ------------------------------------------------------------------ parameters
static double param_at(const AParam *p, double t)
{
    double v = p->base, vt = 0;
    for (int i = 0; i < p->nev; i++) {
        const AEv *e = &p->ev[i];
        if (e->type == AP_LINEAR || e->type == AP_EXP) {
            if (t < e->t) {
                if (e->t <= vt)
                    return e->v;
                double f = (t - vt) / (e->t - vt);
                if (f < 0)
                    return v;
                if (e->type == AP_LINEAR)
                    return v + (e->v - v) * f;
                if (v * e->v > 0)
                    return v * pow(e->v / v, f);
                return v;
            }
            v = e->v;
            vt = e->t;
        } else if (e->t > t) {
            return v;
        } else if (e->type == AP_SET) {
            v = e->v;
            vt = e->t;
        } else {   // setTarget: approaches e->v from v, until the next event
            double next = i + 1 < p->nev ? p->ev[i + 1].t : INFINITY;
            double tc = e->tc > 0 ? e->tc : 1e-9;
            if (t < next)
                return e->v + (v - e->v) * exp(-(t - e->t) / tc);
            v = e->v + (v - e->v) * exp(-(next - e->t) / tc);
            vt = next;
        }
    }
    return v;
}

// Drops events that lie fully in the past (keeping the value they settled on).
static void param_collapse(AParam *p, double now)
{
    int k = 0;
    while (k < p->nev && p->ev[k].t <= now)
        k++;
    if (k == 0)
        return;
    if (p->ev[k - 1].type == AP_TARGET)
        return;   // still approaching its target
    if (k < p->nev && (p->ev[k].type == AP_LINEAR || p->ev[k].type == AP_EXP)) {
        // the next ramp starts at the last past event: keep that one as a set
        double v = param_at(p, p->ev[k - 1].t);
        AEv keep = {AP_SET, p->ev[k - 1].t, v, 0};
        memmove(p->ev + 1, p->ev + k, sizeof(AEv) * (p->nev - k));
        p->ev[0] = keep;
        p->nev -= k - 1;
        return;
    }
    p->base = param_at(p, now);
    memmove(p->ev, p->ev + k, sizeof(AEv) * (p->nev - k));
    p->nev -= k;
}

static void param_event_locked(MvmzANode *n, int pi, int type, double time, double value, double tc)
{
    AParam *p = &n->p[pi];
    double now = (double)g_frame / RATE;
    if (time < 0)
        time = 0;
    if ((type == AP_LINEAR || type == AP_EXP) && p->nev == 0) {
        // a ramp with nothing before it starts now, from the current value (as Chrome does)
        AEv s = {AP_SET, now, p->base, 0};
        p->ev[p->nev++] = s;
    }
    if (p->nev == MAX_EV)
        param_collapse(p, now);
    if (p->nev == MAX_EV) {   // still full: drop the oldest
        memmove(p->ev, p->ev + 1, sizeof(AEv) * (MAX_EV - 1));
        p->nev--;
    }
    // insert in time order, after events at the same time (a same-type event at the same time replaces)
    int i = p->nev;
    while (i > 0 && p->ev[i - 1].t > time)
        i--;
    if (i > 0 && p->ev[i - 1].t == time && p->ev[i - 1].type == type) {
        p->ev[i - 1].v = value;
        p->ev[i - 1].tc = tc;
    } else {
        memmove(p->ev + i + 1, p->ev + i, sizeof(AEv) * (p->nev - i));
        AEv e = {type, time, value, tc};
        p->ev[i] = e;
        p->nev++;
    }
}

void mvmz_aparam_event(MvmzANode *n, int pi, int type, double time, double value, double tc)
{
    if (pi < 0 || pi >= MAX_PARAMS || !isfinite(time) || !isfinite(value))
        return;
    pthread_mutex_lock(&g_lock);
    param_event_locked(n, pi, type, time, value, tc);
    pthread_mutex_unlock(&g_lock);
}

void mvmz_aparam_cancel(MvmzANode *n, int pi, double time)
{
    if (pi < 0 || pi >= MAX_PARAMS)
        return;
    pthread_mutex_lock(&g_lock);
    AParam *p = &n->p[pi];
    while (p->nev && p->ev[p->nev - 1].t >= time)
        p->nev--;
    pthread_mutex_unlock(&g_lock);
}

void mvmz_aparam_set(MvmzANode *n, int pi, double value)
{
    if (pi < 0 || pi >= MAX_PARAMS || !isfinite(value))
        return;
    pthread_mutex_lock(&g_lock);
    AParam *p = &n->p[pi];
    if (p->nev == 0)
        p->base = value;
    else
        param_event_locked(n, pi, AP_SET, (double)g_frame / RATE, value, 0);
    pthread_mutex_unlock(&g_lock);
}

double mvmz_aparam_value(MvmzANode *n, int pi)
{
    if (pi < 0 || pi >= MAX_PARAMS)
        return 0;
    pthread_mutex_lock(&g_lock);
    double v = param_at(&n->p[pi], (double)g_frame / RATE);
    pthread_mutex_unlock(&g_lock);
    return v;
}

// ------------------------------------------------------------------ sources
void mvmz_asrc_set_buffer(MvmzANode *n, MvmzABuf *b)
{
    pthread_mutex_lock(&g_lock);
    if (b)
        b->refs++;
    stream_close(n);
    abuf_unref_locked(n->buf);
    n->buf = b;
    pthread_mutex_unlock(&g_lock);
}

void mvmz_asrc_set_loop(MvmzANode *n, int loop, double start, double end)
{
    pthread_mutex_lock(&g_lock);
    n->loop = loop;
    n->loop_start = start;
    n->loop_end = end;
    pthread_mutex_unlock(&g_lock);
}

void mvmz_asrc_start(MvmzANode *n, double when, double offset, double duration)
{
    pthread_mutex_lock(&g_lock);
    if (n->state == S_IDLE) {
        int64_t f = isfinite(when) ? (int64_t)llround(when * RATE) : 0;
        n->start_frame = f > g_frame ? f : g_frame;
        n->offset = isfinite(offset) && offset > 0 ? offset : 0;
        n->duration = isfinite(duration) && duration >= 0 ? duration : -1;
        n->state = S_SCHEDULED;
        n->started = 0;
        if (!arr_add(&g_active, &g_nactive, &g_cactive, n))
            n->refs++;
    }
    pthread_mutex_unlock(&g_lock);
}

void mvmz_asrc_stop(MvmzANode *n, double when)
{
    pthread_mutex_lock(&g_lock);
    if (n->state == S_SCHEDULED) {
        int64_t f = isfinite(when) ? (int64_t)llround(when * RATE) : 0;
        n->stop_frame = f > g_frame ? f : g_frame;
    }
    pthread_mutex_unlock(&g_lock);
}

double mvmz_asrc_position(MvmzANode *n)
{
    pthread_mutex_lock(&g_lock);
    double r = n->buf && n->started ? n->pos / n->buf->rate : -1;
    pthread_mutex_unlock(&g_lock);
    return r;
}

static void src_end(MvmzANode *n)
{
    if (n->state == S_ENDED)
        return;
    n->state = S_ENDED;
    stream_close(n);
    if (n->js_id > 0 && g_nended < (int)(sizeof g_ended / sizeof g_ended[0]))
        g_ended[g_nended++] = n->js_id;
}

static void stream_window(MvmzANode *n, int64_t f);

// Frame f of the buffer into s[0..1] (mono duplicated). 0 past the end.
static int buf_frame(MvmzANode *n, int64_t f, float s[2])
{
    MvmzABuf *b = n->buf;
    if (f < 0 || f >= b->frames) {
        s[0] = s[1] = 0;
        return 0;
    }
    if (b->pcm) {
        const int16_t *p = b->pcm + f * b->channels;
        s[0] = p[0] * (1.0f / 32768);
        s[1] = b->channels == 2 ? p[1] * (1.0f / 32768) : s[0];
        return 1;
    }
    if (f < n->win_start || f >= n->win_start + n->win_len) {
        double t0 = mvmz_mono_ms();
        stream_window(n, f);
        mvmz_audio_stats.stream_ms += mvmz_mono_ms() - t0;
        if (f < n->win_start || f >= n->win_start + n->win_len) {
            s[0] = s[1] = 0;
            return 0;
        }
    }
    const float *p = n->win + (f - n->win_start) * 2;
    s[0] = p[0];
    s[1] = p[1];
    return 1;
}

// Decodes the window of a streamed buffer that starts at frame f (audio thread, under g_lock).
// On failure the window does not hold f.
static void stream_window(MvmzANode *n, int64_t f)
{
    MvmzABuf *b = n->buf;
    if (!n->vf) {
        n->vf = calloc(1, sizeof *n->vf);
        if (!n->win)
            n->win = malloc(sizeof(float) * 2 * STREAM_WIN);
        n->mf.d = b->ogg;
        n->mf.n = b->ogg_len;
        n->mf.pos = 0;
        if (!n->vf || !n->win || ov_open_callbacks(&n->mf, n->vf, NULL, 0, k_mem_cb) < 0) {
            free(n->vf);
            n->vf = NULL;
            return;
        }
        n->vf_next = 0;
    }
    if (f != n->vf_next) {
        if (ov_pcm_seek(n->vf, f))
            return;
        n->vf_next = f;
    }
    n->win_start = f;
    n->win_len = 0;
    int sec;
    while (n->win_len < STREAM_WIN) {
        float **pcm;
        long got = ov_read_float(n->vf, &pcm, STREAM_WIN - n->win_len, &sec);
        if (got == OV_HOLE)
            continue;
        if (got <= 0)
            break;
        const float *l = pcm[0], *r = b->channels == 2 ? link_ch(n->vf, sec, pcm, 1) : pcm[0];
        for (long i = 0; i < got; i++) {
            n->win[(n->win_len + i) * 2] = l[i];
            n->win[(n->win_len + i) * 2 + 1] = r[i];
        }
        n->win_len += (int)got;
    }
    n->vf_next = n->win_start + n->win_len;
}

// One block of source n. audible 0: the graph does not reach it; time passes and it ends as
// usual, but nothing is decoded or mixed.
static void src_render(MvmzANode *n, int audible)
{
    memset(n->L, 0, sizeof n->L);
    memset(n->R, 0, sizeof n->R);
    n->ch = n->buf ? n->buf->channels : 1;
    if (n->state != S_SCHEDULED)
        return;
    if (!n->buf) {   // nothing to play: ends at its start (or stop) time
        if (n->start_frame < g_frame + B || (n->stop_frame >= 0 && n->stop_frame < g_frame + B))
            src_end(n);
        return;
    }
    MvmzABuf *b = n->buf;
    double t = (double)g_frame / RATE;
    double rate = param_at(&n->p[0], t) * pow(2.0, param_at(&n->p[1], t) / 1200.0);
    if (!(rate >= 0))
        rate = 0;
    double step = rate * b->rate / RATE;
    double len = (double)b->frames;
    double ls = 0, le = len;
    if (n->loop && n->loop_start >= 0 && n->loop_end > 0 && n->loop_start < n->loop_end) {
        ls = n->loop_start * b->rate;
        le = n->loop_end * b->rate;
        if (le > len)
            le = len;
        if (ls >= le) {
            ls = 0;
            le = len;
        }
    }
    double dur = n->duration >= 0 ? n->duration * b->rate : -1;
    for (int i = 0; i < B; i++) {
        int64_t f = g_frame + i;
        if (f < n->start_frame)
            continue;
        if (n->stop_frame >= 0 && f >= n->stop_frame) {
            src_end(n);
            return;
        }
        if (!n->started) {
            n->started = 1;
            n->pos = n->offset * b->rate;
            if (n->pos > len)
                n->pos = len;
            n->played = 0;
        }
        if (n->loop && le > ls) {
            if (n->pos >= le)
                n->pos = ls + fmod(n->pos - ls, le - ls);
        } else if (n->pos >= len) {
            src_end(n);
            return;
        }
        if (dur >= 0 && n->played >= dur) {
            src_end(n);
            return;
        }
        if (!audible) {
            n->pos += step;
            n->played += step;
            continue;
        }
        int64_t i0 = (int64_t)n->pos;
        float fr = (float)(n->pos - (double)i0);
        float s0[2], s1[2];
        buf_frame(n, i0, s0);
        int64_t i1 = i0 + 1;
        if (n->loop && le > ls && (double)i1 >= le)
            i1 = (int64_t)ls;
        if (fr > 0)
            buf_frame(n, i1, s1);
        else
            s1[0] = s1[1] = 0;
        n->L[i] = s0[0] + (s1[0] - s0[0]) * fr;
        n->R[i] = s0[1] + (s1[1] - s0[1]) * fr;
        n->pos += step;
        n->played += step;
    }
    if (audible)
        mvmz_audio_stats.sources_playing++;
}

// ------------------------------------------------------------------ graph rendering
static void render_node(MvmzANode *n);

static void mix_inputs(MvmzANode *n)
{
    memset(n->L, 0, sizeof n->L);
    memset(n->R, 0, sizeof n->R);
    int ch = 1;
    for (int i = 0; i < n->nins; i++) {
        render_node(n->ins[i]);
        if (n->ins[i]->ch == 2)
            ch = 2;
    }
    for (int i = 0; i < n->nins; i++) {
        MvmzANode *in = n->ins[i];
        if (in->ch == 2 || ch == 1) {
            for (int k = 0; k < B; k++) {
                n->L[k] += in->L[k];
                n->R[k] += in->R[k];
            }
        } else {   // mono into stereo: both sides
            for (int k = 0; k < B; k++) {
                n->L[k] += in->L[k];
                n->R[k] += in->L[k];
            }
        }
    }
    n->ch = ch;
}

static void pan_block(MvmzANode *n, double azimuth)   // azimuth in degrees, -90..90
{
    if (n->ch == 1) {
        double x = (azimuth + 90) / 180;
        float gl = (float)cos(x * M_PI / 2), gr = (float)sin(x * M_PI / 2);
        for (int k = 0; k < B; k++) {
            float m = n->L[k];
            n->L[k] = m * gl;
            n->R[k] = m * gr;
        }
    } else {
        double x = azimuth <= 0 ? (azimuth + 90) / 90 : azimuth / 90;
        float gl = (float)cos(x * M_PI / 2), gr = (float)sin(x * M_PI / 2);
        for (int k = 0; k < B; k++) {
            float l = n->L[k], r = n->R[k];
            if (azimuth <= 0) {
                n->L[k] = l + r * gl;
                n->R[k] = r * gr;
            } else {
                n->L[k] = l * gl;
                n->R[k] = r + l * gr;
            }
        }
    }
    n->ch = 2;
}

// Web Audio "azimuth and elevation" for the default listener (origin, facing -z, up +y).
static double panner_azimuth(double x, double y, double z)
{
    double len = sqrt(x * x + y * y + z * z);
    if (len < 1e-9)
        return 0;
    x /= len;
    y /= len;
    z /= len;
    // projection onto the listener's horizontal plane (up = +y)
    double px = x, pz = z, pl = sqrt(px * px + pz * pz);
    if (pl < 1e-9)
        return 0;
    px /= pl;
    pz /= pl;
    double az = acos(px > 1 ? 1 : px < -1 ? -1 : px) * 180 / M_PI;   // against right = +x
    if (-pz < 0)   // behind (forward is -z)
        az = 360 - az;
    if (az >= 0 && az <= 270)
        az = 90 - az;
    else
        az = 450 - az;
    if (az < -90)
        az = -180 - az;
    if (az > 90)
        az = 180 - az;
    return az;
}

static void render_node(MvmzANode *n)
{
    if (n->serial == g_block)
        return;
    n->serial = g_block;
    if (n->type == AN_SOURCE) {
        src_render(n, 1);
        return;
    }
    mix_inputs(n);
    double t0 = (double)g_frame / RATE, t1 = (double)(g_frame + B) / RATE;
    switch (n->type) {
    case AN_GAIN: {
        float g0 = (float)param_at(&n->p[0], t0), g1 = (float)param_at(&n->p[0], t1);
        if (g0 == 1 && g1 == 1)
            break;
        for (int k = 0; k < B; k++) {
            float g = g0 + (g1 - g0) * k / B;
            n->L[k] *= g;
            n->R[k] *= g;
        }
        break;
    }
    case AN_PANNER:
        pan_block(n, panner_azimuth(param_at(&n->p[0], t0), param_at(&n->p[1], t0), param_at(&n->p[2], t0)));
        break;
    case AN_STEREO_PANNER: {
        double p = param_at(&n->p[0], t0);
        p = p < -1 ? -1 : p > 1 ? 1 : p;
        pan_block(n, p * 90);
        break;
    }
    default:
        break;
    }
}

static void render_block(void)
{
    g_block++;
    mvmz_audio_stats.sources_playing = 0;
    if (g_dest) {
        render_node(g_dest);
        if (g_dest->ch == 1)
            memcpy(g_dest->R, g_dest->L, sizeof g_dest->L);
        memcpy(g_outL, g_dest->L, sizeof g_outL);
        memcpy(g_outR, g_dest->R, sizeof g_outR);
    } else {
        memset(g_outL, 0, sizeof g_outL);
        memset(g_outR, 0, sizeof g_outR);
    }
    // sources the graph did not reach this block, then release the ones that ended
    for (int i = 0; i < g_nactive; i++) {
        MvmzANode *n = g_active[i];
        if (n->serial != g_block) {
            n->serial = g_block;
            src_render(n, 0);
        }
    }
    for (int i = 0; i < g_nactive;) {
        MvmzANode *n = g_active[i];
        if (n->state == S_SCHEDULED) {
            i++;
            continue;
        }
        g_active[i] = g_active[--g_nactive];
        node_unref_locked(n);
    }
    g_frame += B;
    mvmz_audio_stats.frames = g_frame;
}

void mvmz_audio_render(int16_t *out, int frames)
{
    const int frames_asked = frames;
    pthread_mutex_lock(&g_lock);
    double t0 = mvmz_mono_ms();
    float m = (float)g_master;
    while (frames > 0) {
        if (g_out_used >= B) {
            render_block();
            for (int i = 0; i < B; i++) {
                g_outL[i] *= m;
                g_outR[i] *= m;
            }
            limiter_block(g_outL, g_outR, B);
            g_out_used = 0;
        }
        int n = B - g_out_used;
        if (n > frames)
            n = frames;
        float pl = mvmz_audio_stats.peak[0], pr = mvmz_audio_stats.peak[1];
        int clipped = 0;
        for (int i = 0; i < n; i++) {
            float l = g_outL[g_out_used + i], r = g_outR[g_out_used + i];
            pl = fmaxf(pl, fabsf(l));
            pr = fmaxf(pr, fabsf(r));
            clipped += (fabsf(l) > 1.0f) + (fabsf(r) > 1.0f);
            *out++ = to16(l);
            *out++ = to16(r);
        }
        mvmz_audio_stats.peak[0] = pl;
        mvmz_audio_stats.peak[1] = pr;
        mvmz_audio_stats.stats_peak = fmaxf(mvmz_audio_stats.stats_peak, fmaxf(pl, pr));
        mvmz_audio_stats.clipped += clipped;
        g_out_used += n;
        frames -= n;
    }
    double ms = mvmz_mono_ms() - t0;
    mvmz_audio_stats.render_ms += ms;
    mvmz_audio_stats.render_calls++;
    if (ms > mvmz_audio_stats.render_max_ms)
        mvmz_audio_stats.render_max_ms = ms;
    if (ms > frames_asked * 1000.0 / RATE)
        mvmz_audio_stats.render_late++;
    pthread_mutex_unlock(&g_lock);
}

float mvmz_audio_take_stats_peak(void)
{
    pthread_mutex_lock(&g_lock);
    float p = mvmz_audio_stats.stats_peak;
    mvmz_audio_stats.stats_peak = 0;
    pthread_mutex_unlock(&g_lock);
    return p;
}

void mvmz_audio_take_peak(float peak[2])
{
    pthread_mutex_lock(&g_lock);
    peak[0] = mvmz_audio_stats.peak[0];
    peak[1] = mvmz_audio_stats.peak[1];
    mvmz_audio_stats.peak[0] = mvmz_audio_stats.peak[1] = 0;
    pthread_mutex_unlock(&g_lock);
}

// ------------------------------------------------------------------ housekeeping (JS thread)
static int node_dead(MvmzANode *n)
{
    if (!n->js_dropped)
        return 0;
    if (n->type == AN_SOURCE)
        return n->state == S_ENDED || n->state == S_IDLE;
    return n->nins == 0;
}

static void prune(MvmzANode *n, int depth)
{
    if (depth > 64)
        return;
    for (int i = 0; i < n->nins;) {
        MvmzANode *in = n->ins[i];
        prune(in, depth + 1);
        if (node_dead(in)) {
            memmove(n->ins + i, n->ins + i + 1, sizeof *n->ins * (n->nins - i - 1));
            n->nins--;
            arr_remove(in->outs, &in->nouts, n);
            node_unref_locked(in);
        } else {
            i++;
        }
    }
    double now = (double)g_frame / RATE;
    for (int k = 0; k < MAX_PARAMS; k++)
        if (n->p[k].nev)
            param_collapse(&n->p[k], now);
}

int mvmz_audio_take_ended(int *ids, int max)
{
    pthread_mutex_lock(&g_lock);
    if (g_dest)
        prune(g_dest, 0);
    int n = g_nended < max ? g_nended : max;
    memcpy(ids, g_ended, sizeof *ids * n);
    memmove(g_ended, g_ended + n, sizeof *g_ended * (g_nended - n));
    g_nended -= n;
    pthread_mutex_unlock(&g_lock);
    return n;
}

double mvmz_audio_time(void)
{
    pthread_mutex_lock(&g_lock);
    double t = (double)g_frame / RATE;
    pthread_mutex_unlock(&g_lock);
    return t;
}

void mvmz_audio_set_master(double gain)
{
    pthread_mutex_lock(&g_lock);
    g_master = gain < 0 ? 0 : gain > 1 ? 1 : gain;
    pthread_mutex_unlock(&g_lock);
}

static void wr32(FILE *f, uint32_t v)
{
    uint8_t b[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)};
    fwrite(b, 1, 4, f);
}

static void wav_header(FILE *f, uint32_t frames)
{
    fseek(f, 0, SEEK_SET);
    fwrite("RIFF", 1, 4, f);
    wr32(f, 36 + frames * 4);
    fwrite("WAVEfmt ", 1, 8, f);
    wr32(f, 16);
    uint8_t fmt[4] = {1, 0, 2, 0};   // PCM, stereo
    fwrite(fmt, 1, 4, f);
    wr32(f, RATE);
    wr32(f, RATE * 4);
    uint8_t ba[4] = {4, 0, 16, 0};
    fwrite(ba, 1, 4, f);
    fwrite("data", 1, 4, f);
    wr32(f, frames * 4);
}

void mvmz_audio_pump_to(double seconds)
{
    if (!g_sink_checked) {
        g_sink_checked = 1;
        const char *p = getenv("MVMZ_AUDIO_WAV");
        if (p && *p) {
            g_wav = fopen(p, "wb");
            if (g_wav) {
                wav_header(g_wav, 0);
                mvmz_log("audio: writing the output to %s", p);
            }
        }
    }
    int64_t target = (int64_t)(seconds * RATE);
    int16_t buf[B * 2];
    for (int guard = 0; guard < 4096; guard++) {
        pthread_mutex_lock(&g_lock);
        int64_t have = g_frame - (B - g_out_used);   // frames handed out so far
        pthread_mutex_unlock(&g_lock);
        if (have >= target)
            break;
        mvmz_audio_render(buf, B);
        if (g_wav) {
            fwrite(buf, sizeof buf, 1, g_wav);
            g_wav_frames += B;
        }
    }
}

void mvmz_audio_close_sink(void)
{
    if (g_wav) {
        wav_header(g_wav, (uint32_t)g_wav_frames);
        fclose(g_wav);
        g_wav = NULL;
    }
}
