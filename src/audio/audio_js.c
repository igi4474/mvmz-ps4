// host.audio: the mixer (mixer.h) for src/audio/webaudio.js.
//   decode(ArrayBuffer) -> buffer or null          fromFloat([Float32Array], frames, rate) -> buffer
//   decodeAsync(bytes, fn(buffer | null))          the decode on a worker thread (host/workers.h)
//   info(buffer) -> [channels, frames, rate]        readChannel(buffer, c) -> Float32Array
//   node(type, jsId) -> node    destination() -> node    connect(a, b)    disconnect(a, b | null)
//   param(node, i, type, time, value, tc)   cancel(node, i, time)   paramSet(node, i, v)   paramValue(node, i)
//   setBuffer(src, buffer | null)   setLoop(src, loop, start, end)   start(src, when, offset, duration)
//   stop(src, when)   position(src)   time()   setEndedHandler(fn(ids))   setMaster(gain)
#include "audio/audio_js.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "audio/mixer.h"
#include "host/log.h"
#include "host/workers.h"
#include "js/loop.h"

// sounds longer than this keep their Ogg data and decode while playing
#define STREAM_SEC 12.0

static mjs_class_id g_buf_class, g_node_class, g_vorbis_class;
static mjs_ref g_ended_fn = MJS_NULL;
static int g_device;

static void buf_finalizer(mjs_rt *rt, void *opaque)
{
    if (opaque)
        mvmz_abuf_unref(opaque);
}

static void node_finalizer(mjs_rt *rt, void *opaque)
{
    if (opaque)
        mvmz_anode_unref(opaque);
}

static void vorbis_finalizer(mjs_rt *rt, void *opaque)
{
    mvmz_vorbis_close(opaque);
}

static double num(mjs_ctx *ctx, mjs_val v)
{
    double d;
    if (mjs_to_float64(ctx, &d, v))
        return NAN;
    return d;
}

static MvmzANode *node_arg(mjs_ctx *ctx, mjs_val v)
{
    return mjs_get_opaque(v, g_node_class);
}

static mjs_val wrap_buf(mjs_ctx *ctx, MvmzABuf *b)
{
    if (!b)
        return MJS_NULL;
    mjs_val o = mjs_new_object_class(ctx, g_buf_class, b);
    if (mjs_is_exception(o))
        mvmz_abuf_unref(b);
    else   // decoded PCM can be tens of MB: for JSC's collector (mvmz_js.h)
        mjs_set_extra_memory(ctx, o, mvmz_abuf_bytes(b));
    return o;
}

static uint8_t *bytes_of(mjs_ctx *ctx, mjs_val v, size_t *len)
{
    uint8_t *p;
    return mjs_get_bytes(ctx, v, &p, len) ? NULL : p;
}

// a Float32Array over a whole ArrayBuffer (consumed)
static mjs_val float32_over(mjs_ctx *ctx, mjs_val ab)
{
    if (mjs_is_exception(ab))
        return ab;
    mjs_val r = mjs_new_typed_array_over(ctx, ab, MJS_TA_FLOAT32);
    mjs_free(ctx, ab);
    return r;
}

MJS_FN(a_decode)
{
    size_t len;
    uint8_t *p = bytes_of(ctx, argv[0], &len);
    if (!p)
        return MJS_NULL;
    return wrap_buf(ctx, mvmz_abuf_from_ogg(p, len, STREAM_SEC));
}

// ---- decodes on the worker pool
typedef struct {
    uint8_t *bytes;
    size_t len;
    MvmzABuf *result;
    mjs_ref fn;
} DecodeJob;

static void decode_run(void *data)
{
    DecodeJob *j = data;
    j->result = mvmz_abuf_from_ogg(j->bytes, j->len, STREAM_SEC);
    free(j->bytes);
    j->bytes = NULL;
}

static void decode_done(void *vctx, void *data, int cancelled)
{
    mjs_ctx *ctx = vctx;
    DecodeJob *j = data;
    free(j->bytes);
    if (cancelled) {
        if (j->result)
            mvmz_abuf_unref(j->result);
    } else {
        mjs_val b = j->result ? wrap_buf(ctx, j->result) : MJS_NULL;
        mjs_val r = mjs_call(ctx, j->fn, MJS_UNDEFINED, 1, &b);
        if (mjs_is_exception(r))
            mvmz_loop_report_exception(ctx);
        mjs_free(ctx, r);
        mjs_free(ctx, b);
        mvmz_loop_microtasks(ctx);
    }
    mjs_ref_clear(ctx, &j->fn);
    free(j);
}

MJS_FN(a_decode_async)
{
    size_t len;
    uint8_t *p = bytes_of(ctx, argv[0], &len);
    if (!mjs_is_function(ctx, argv[1]))
        return mjs_throw_type_error(ctx, "decodeAsync: no callback");
    DecodeJob *j = calloc(1, sizeof *j);
    if (!j)
        return mjs_throw_out_of_memory(ctx);
    if (p && len) {
        j->bytes = malloc(len);
        if (!j->bytes) {
            free(j);
            return mjs_throw_out_of_memory(ctx);
        }
        memcpy(j->bytes, p, len);
        j->len = len;
    }
    mjs_ref_init(&j->fn);
    mjs_ref_set(ctx, MJS_UNDEFINED, &j->fn, argv[1]);
    mvmz_workers_submit(decode_run, decode_done, j);
    return MJS_UNDEFINED;
}

MJS_FN(a_from_float)
{
    int64_t nch = 0;
    if (mjs_get_length(ctx, argv[0], &nch) || nch < 1)
        return MJS_NULL;
    if (nch > 2)
        nch = 2;
    int64_t frames = (int64_t)num(ctx, argv[1]);
    int rate = (int)num(ctx, argv[2]);
    const float *ch[2];
    mjs_val keep[2] = {MJS_UNDEFINED, MJS_UNDEFINED};
    for (int c = 0; c < nch; c++)   // every channel object first: a getter may free another's bytes
        keep[c] = mjs_get_property_uint32(ctx, argv[0], c);
    for (int c = 0; c < nch; c++) {
        size_t len;
        uint8_t *p = bytes_of(ctx, keep[c], &len);
        if (!p || len < (size_t)frames * sizeof(float)) {
            mjs_free(ctx, keep[0]);
            mjs_free(ctx, keep[1]);
            return MJS_NULL;
        }
        ch[c] = (const float *)p;
    }
    MvmzABuf *b = mvmz_abuf_from_float(ch, (int)nch, frames, rate);
    mjs_free(ctx, keep[0]);
    mjs_free(ctx, keep[1]);
    return wrap_buf(ctx, b);
}

MJS_FN(a_info)
{
    MvmzABuf *b = mjs_get_opaque(argv[0], g_buf_class);
    if (!b)
        return MJS_NULL;
    int ch, rate;
    int64_t frames;
    mvmz_abuf_info(b, &ch, &frames, &rate);
    mjs_val a = mjs_new_array(ctx);
    mjs_set_property_uint32(ctx, a, 0, mjs_new_int32(ctx, ch));
    mjs_set_property_uint32(ctx, a, 1, mjs_new_int64(ctx, frames));
    mjs_set_property_uint32(ctx, a, 2, mjs_new_int32(ctx, rate));
    return a;
}


MJS_FN(a_read_channel)
{
    MvmzABuf *b = mjs_get_opaque(argv[0], g_buf_class);
    if (!b)
        return MJS_NULL;
    int ch, rate;
    int64_t frames;
    mvmz_abuf_info(b, &ch, &frames, &rate);
    mjs_val ab = mjs_new_array_buffer(ctx, (size_t)frames * sizeof(float));
    uint8_t *out;
    size_t olen;
    if (mjs_is_exception(ab) || mjs_get_bytes(ctx, ab, &out, &olen)) {
        mjs_free(ctx, ab);
        return MJS_EXCEPTION;
    }
    mvmz_abuf_read_channel(b, (int)num(ctx, argv[1]), (float *)out, frames);
    return float32_over(ctx, ab);
}

// vorbisOpen(bytes) -> stream or null; vorbisInfo(stream) -> [channels, rate];
// vorbisRead(stream, maxFrames) -> [Float32Array per channel] or null at the end;
// vorbisReadAsync(stream, maxFrames, fn(result)): the read on a worker thread (one at a time per
// stream: the job holds the stream object, so it cannot be finalized meanwhile)
MJS_FN(a_vorbis_open)
{
    size_t len;
    uint8_t *p = bytes_of(ctx, argv[0], &len);
    MvmzVorbis *v = p ? mvmz_vorbis_open(p, len) : NULL;
    if (!v)
        return MJS_NULL;
    mjs_val o = mjs_new_object_class(ctx, g_vorbis_class, v);
    if (mjs_is_exception(o))
        mvmz_vorbis_close(v);
    return o;
}

MJS_FN(a_vorbis_info)
{
    MvmzVorbis *v = mjs_get_opaque(argv[0], g_vorbis_class);
    if (!v)
        return MJS_NULL;
    int ch, rate;
    mvmz_vorbis_info(v, &ch, &rate);
    mjs_val a = mjs_new_array(ctx);
    mjs_set_property_uint32(ctx, a, 0, mjs_new_int32(ctx, ch));
    mjs_set_property_uint32(ctx, a, 1, mjs_new_int32(ctx, rate));
    return a;
}

MJS_FN(a_vorbis_read)
{
    MvmzVorbis *v = mjs_get_opaque(argv[0], g_vorbis_class);
    long max = (long)num(ctx, argv[1]);
    if (!v || max <= 0)
        return MJS_NULL;
    if (max > 1 << 20)
        max = 1 << 20;
    int ch, rate;
    mvmz_vorbis_info(v, &ch, &rate);
    if (ch < 1 || ch > 8)
        return MJS_NULL;
    float *out[8];
    for (int c = 0; c < ch; c++) {
        out[c] = malloc(max * sizeof(float) + 4);
        if (!out[c]) {
            for (int k = 0; k < c; k++)
                free(out[k]);
            return mjs_throw_out_of_memory(ctx);
        }
    }
    long got = mvmz_vorbis_read(v, out, max);
    if (got <= 0) {
        for (int c = 0; c < ch; c++)
            free(out[c]);
        return MJS_NULL;
    }
    mjs_val a = mjs_new_array(ctx);
    for (int c = 0; c < ch; c++) {
        float *shrunk = realloc(out[c], got * sizeof(float) + 4);
        if (shrunk)
            out[c] = shrunk;
        mjs_set_property_uint32(ctx, a, c, float32_over(ctx, mjs_new_array_buffer_malloced(ctx, out[c], got * sizeof(float))));
    }
    return a;
}

static void free_nothing(void *data)
{
    (void)data;
}

typedef struct {
    MvmzVorbis *v;
    mjs_ref stream, fn;
    long max, got;
    int ch;
    float *out[8];
} ReadJob;

static void read_run(void *data)
{
    ReadJob *j = data;
    j->got = mvmz_vorbis_read(j->v, j->out, j->max);
}

static void read_done(void *vctx, void *data, int cancelled)
{
    mjs_ctx *ctx = vctx;
    ReadJob *j = data;
    mjs_val res = MJS_NULL;
    if (!cancelled && j->got > 0) {
        res = mjs_new_array(ctx);
        for (int c = 0; c < j->ch; c++) {
            float *shrunk = realloc(j->out[c], j->got * sizeof(float) + 4);
            if (shrunk)
                j->out[c] = shrunk;
            // malloc'd on a worker thread (the JS allocator is the JS thread's)
            mjs_val ab = mjs_new_array_buffer_malloced(ctx, j->out[c], j->got * sizeof(float));
            j->out[c] = NULL;   // the ArrayBuffer owns it now
            mjs_set_property_uint32(ctx, res, c, float32_over(ctx, ab));
        }
    }
    for (int c = 0; c < j->ch; c++)
        free(j->out[c]);
    if (!cancelled) {
        mjs_val r = mjs_call(ctx, j->fn, MJS_UNDEFINED, 1, &res);
        if (mjs_is_exception(r))
            mvmz_loop_report_exception(ctx);
        mjs_free(ctx, r);
        mvmz_loop_microtasks(ctx);
    }
    mjs_free(ctx, res);
    mjs_ref_clear(ctx, &j->fn);
    mjs_ref_clear(ctx, &j->stream);
    free(j);
}

MJS_FN(a_vorbis_read_async)
{
    MvmzVorbis *v = mjs_get_opaque(argv[0], g_vorbis_class);
    long max = (long)num(ctx, argv[1]);
    if (!mjs_is_function(ctx, argv[2]))
        return mjs_throw_type_error(ctx, "vorbisReadAsync: no callback");
    ReadJob *j = calloc(1, sizeof *j);
    if (!j)
        return mjs_throw_out_of_memory(ctx);
    int ch = 0, rate;
    if (v)
        mvmz_vorbis_info(v, &ch, &rate);
    if (max > 1 << 20)
        max = 1 << 20;
    if (v && max > 0 && ch >= 1 && ch <= 8) {
        j->v = v;
        j->max = max;
        j->ch = ch;
        for (int c = 0; c < ch; c++)
            if (!(j->out[c] = malloc(max * sizeof(float) + 4)))
                j->v = NULL;
    }
    if (!j->v) {   // nothing to read: complete with null at the next drain
        j->max = 0;
    }
    mjs_ref_init(&j->stream);
    mjs_ref_init(&j->fn);
    mjs_ref_set(ctx, MJS_UNDEFINED, &j->stream, argv[0]);
    mjs_ref_set(ctx, MJS_UNDEFINED, &j->fn, argv[2]);
    mvmz_workers_submit(j->v ? read_run : free_nothing, read_done, j);
    return MJS_UNDEFINED;
}

// stats() -> {playing, nodes, buffers, frames, pcmBytes, peakL, peakR, limited}; reading resets the
// peaks; limited: output frames the limiter turned down so far
MJS_FN(a_stats)
{
    float peak[2];
    mvmz_audio_take_peak(peak);
    mjs_val o = mjs_new_object(ctx);
    mjs_set_property_str(ctx, o, "playing", mjs_new_int32(ctx, mvmz_audio_stats.sources_playing));
    mjs_set_property_str(ctx, o, "nodes", mjs_new_int32(ctx, mvmz_audio_stats.nodes));
    mjs_set_property_str(ctx, o, "buffers", mjs_new_int32(ctx, mvmz_audio_stats.buffers));
    mjs_set_property_str(ctx, o, "frames", mjs_new_float64(ctx, (double)mvmz_audio_stats.frames));
    mjs_set_property_str(ctx, o, "pcmBytes", mjs_new_float64(ctx, (double)mvmz_audio_stats.pcm_bytes));
    mjs_set_property_str(ctx, o, "peakL", mjs_new_float64(ctx, peak[0]));
    mjs_set_property_str(ctx, o, "limited", mjs_new_int32(ctx, mvmz_audio_limited));
    mjs_set_property_str(ctx, o, "peakR", mjs_new_float64(ctx, peak[1]));
    return o;
}

MJS_FN(a_node)
{
    int type = (int)num(ctx, argv[0]);
    if (type < AN_SOURCE || type > AN_PASS)
        type = AN_PASS;
    MvmzANode *n = mvmz_anode_new(type, (int)num(ctx, argv[1]));
    if (!n)
        return mjs_throw_out_of_memory(ctx);
    mjs_val o = mjs_new_object_class(ctx, g_node_class, n);
    if (mjs_is_exception(o))
        mvmz_anode_unref(n);
    return o;
}

MJS_FN(a_destination)
{
    MvmzANode *n = mvmz_anode_destination();
    mjs_val o = mjs_new_object_class(ctx, g_node_class, n);
    if (mjs_is_exception(o))
        mvmz_anode_unref(n);
    return o;
}

MJS_FN(a_connect)
{
    MvmzANode *a = node_arg(ctx, argv[0]), *b = node_arg(ctx, argv[1]);
    if (a && b)
        mvmz_anode_connect(a, b);
    return MJS_UNDEFINED;
}

MJS_FN(a_disconnect)
{
    MvmzANode *a = node_arg(ctx, argv[0]), *b = argc > 1 ? node_arg(ctx, argv[1]) : NULL;
    if (a)
        mvmz_anode_disconnect(a, b);
    return MJS_UNDEFINED;
}

MJS_FN(a_param)
{
    MvmzANode *n = node_arg(ctx, argv[0]);
    if (n)
        mvmz_aparam_event(n, (int)num(ctx, argv[1]), (int)num(ctx, argv[2]), num(ctx, argv[3]), num(ctx, argv[4]),
                          argc > 5 ? num(ctx, argv[5]) : 0);
    return MJS_UNDEFINED;
}

MJS_FN(a_cancel)
{
    MvmzANode *n = node_arg(ctx, argv[0]);
    if (n)
        mvmz_aparam_cancel(n, (int)num(ctx, argv[1]), num(ctx, argv[2]));
    return MJS_UNDEFINED;
}

MJS_FN(a_param_set)
{
    MvmzANode *n = node_arg(ctx, argv[0]);
    if (n)
        mvmz_aparam_set(n, (int)num(ctx, argv[1]), num(ctx, argv[2]));
    return MJS_UNDEFINED;
}

MJS_FN(a_param_value)
{
    MvmzANode *n = node_arg(ctx, argv[0]);
    return mjs_new_float64(ctx, n ? mvmz_aparam_value(n, (int)num(ctx, argv[1])) : 0);
}

MJS_FN(a_set_buffer)
{
    MvmzANode *n = node_arg(ctx, argv[0]);
    if (n)
        mvmz_asrc_set_buffer(n, mjs_get_opaque(argv[1], g_buf_class));
    return MJS_UNDEFINED;
}

MJS_FN(a_set_loop)
{
    MvmzANode *n = node_arg(ctx, argv[0]);
    if (n)
        mvmz_asrc_set_loop(n, mjs_to_bool(ctx, argv[1]) > 0, num(ctx, argv[2]), num(ctx, argv[3]));
    return MJS_UNDEFINED;
}

MJS_FN(a_start)
{
    MvmzANode *n = node_arg(ctx, argv[0]);
    if (n)
        mvmz_asrc_start(n, num(ctx, argv[1]), num(ctx, argv[2]), num(ctx, argv[3]));
    return MJS_UNDEFINED;
}

MJS_FN(a_stop)
{
    MvmzANode *n = node_arg(ctx, argv[0]);
    if (n)
        mvmz_asrc_stop(n, num(ctx, argv[1]));
    return MJS_UNDEFINED;
}

MJS_FN(a_position)
{
    MvmzANode *n = node_arg(ctx, argv[0]);
    return mjs_new_float64(ctx, n ? mvmz_asrc_position(n) : -1);
}

MJS_FN(a_time)
{
    return mjs_new_float64(ctx, mvmz_audio_time());
}

MJS_FN(a_set_ended)
{
    mjs_ref_set(ctx, MJS_UNDEFINED, &g_ended_fn, argv[0]);
    return MJS_UNDEFINED;
}

MJS_FN(a_set_master)
{
    mvmz_audio_set_master(num(ctx, argv[0]));
    return MJS_UNDEFINED;
}

void mvmz_audio_install(mjs_ctx *ctx, mjs_val host)
{
    mjs_class_register(ctx, &g_buf_class, "AudioData", buf_finalizer, NULL);
    mjs_class_register(ctx, &g_node_class, "AudioNodeHandle", node_finalizer, NULL);
    mjs_class_register(ctx, &g_vorbis_class, "VorbisStream", vorbis_finalizer, NULL);
    mjs_ref_init(&g_ended_fn);
    mjs_val o = mjs_new_object(ctx);
    static const struct {
        const char *name;
        mjs_fn *fn;
        int n;
    } fns[] = {
        {"decode", a_decode, 1},       {"fromFloat", a_from_float, 3}, {"info", a_info, 1},
        {"readChannel", a_read_channel, 2}, {"node", a_node, 2},    {"destination", a_destination, 0},
        {"connect", a_connect, 2},     {"disconnect", a_disconnect, 2}, {"param", a_param, 6},
        {"cancel", a_cancel, 3},       {"paramSet", a_param_set, 3},  {"paramValue", a_param_value, 2},
        {"setBuffer", a_set_buffer, 2}, {"setLoop", a_set_loop, 4},   {"start", a_start, 4},
        {"stop", a_stop, 2},           {"position", a_position, 1},  {"time", a_time, 0},
        {"setEndedHandler", a_set_ended, 1}, {"setMaster", a_set_master, 1},
        {"vorbisOpen", a_vorbis_open, 1}, {"vorbisInfo", a_vorbis_info, 1}, {"vorbisRead", a_vorbis_read, 2},
        {"vorbisReadAsync", a_vorbis_read_async, 3}, {"decodeAsync", a_decode_async, 2},
        {"stats", a_stats, 0},
    };
    for (size_t i = 0; i < sizeof fns / sizeof fns[0]; i++)
        mjs_set_property_str(ctx, o, fns[i].name, mjs_new_function(ctx, fns[i].fn, fns[i].name, fns[i].n));
    mjs_set_property_str(ctx, host, "audio", o);
}

void mvmz_audio_set_device(int on)
{
    g_device = on;
}

void mvmz_audio_js_pump(mjs_ctx *ctx, double now_sec)
{
    if (!g_device)
        mvmz_audio_pump_to(now_sec);
    int ids[64];
    int n;
    while ((n = mvmz_audio_take_ended(ids, 64)) > 0) {
        if (!mjs_is_function(ctx, g_ended_fn))
            continue;
        mjs_val a = mjs_new_array(ctx);
        for (int i = 0; i < n; i++)
            mjs_set_property_uint32(ctx, a, i, mjs_new_int32(ctx, ids[i]));
        mjs_val r = mjs_call(ctx, g_ended_fn, MJS_UNDEFINED, 1, &a);
        mjs_free(ctx, a);
        if (mjs_is_exception(r))
            mvmz_loop_report_exception(ctx);
        mjs_free(ctx, r);
        mvmz_loop_microtasks(ctx);
    }
}

void mvmz_audio_js_free(mjs_ctx *ctx)
{
    mjs_ref_clear(ctx, &g_ended_fn);
    mvmz_audio_close_sink();
}
