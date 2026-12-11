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

static JSClassID g_buf_class, g_node_class, g_vorbis_class;
static JSValue g_ended_fn = JS_UNDEFINED;
static int g_device;

static void buf_finalizer(JSRuntime *rt, JSValue v)
{
    MvmzABuf *b = JS_GetOpaque(v, g_buf_class);
    if (b)
        mvmz_abuf_unref(b);
}

static void node_finalizer(JSRuntime *rt, JSValue v)
{
    MvmzANode *n = JS_GetOpaque(v, g_node_class);
    if (n)
        mvmz_anode_unref(n);
}

static void vorbis_finalizer(JSRuntime *rt, JSValue v)
{
    mvmz_vorbis_close(JS_GetOpaque(v, g_vorbis_class));
}

static JSClassDef k_vorbis_def = {"VorbisStream", .finalizer = vorbis_finalizer};
static JSClassDef k_buf_def = {"AudioData", .finalizer = buf_finalizer};
static JSClassDef k_node_def = {"AudioNodeHandle", .finalizer = node_finalizer};

static double num(JSContext *ctx, JSValueConst v)
{
    double d;
    if (JS_ToFloat64(ctx, &d, v))
        return NAN;
    return d;
}

static MvmzANode *node_arg(JSContext *ctx, JSValueConst v)
{
    return JS_GetOpaque(v, g_node_class);
}

static JSValue wrap_buf(JSContext *ctx, MvmzABuf *b)
{
    if (!b)
        return JS_NULL;
    JSValue o = JS_NewObjectClass(ctx, g_buf_class);
    JS_SetOpaque(o, b);
    return o;
}

static void *ab_realloc(JSRuntime *rt, void *opaque, void *ptr, size_t size)
{
    if (!size) {
        js_free_rt(rt, ptr);
        return NULL;
    }
    return js_realloc_rt(rt, ptr, size);
}

static uint8_t *bytes_of(JSContext *ctx, JSValueConst v, size_t *len)
{
    uint8_t *p = JS_GetArrayBuffer(ctx, len, v);
    if (p)
        return p;
    JS_FreeValue(ctx, JS_GetException(ctx));
    size_t off, n, bpe;
    JSValue ab = JS_GetTypedArrayBuffer(ctx, v, &off, &n, &bpe);
    if (JS_IsException(ab)) {
        JS_FreeValue(ctx, JS_GetException(ctx));
        return NULL;
    }
    size_t total;
    p = JS_GetArrayBuffer(ctx, &total, ab);
    JS_FreeValue(ctx, ab);
    if (!p)
        return NULL;
    *len = n;
    return p + off;
}

static JSValue a_decode(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    size_t len;
    uint8_t *p = bytes_of(ctx, argv[0], &len);
    if (!p)
        return JS_NULL;
    return wrap_buf(ctx, mvmz_abuf_from_ogg(p, len, STREAM_SEC));
}

// ---- decodes on the worker pool
typedef struct {
    uint8_t *bytes;
    size_t len;
    MvmzABuf *result;
    JSValue fn;
} DecodeJob;

static void decode_run(void *data)
{
    DecodeJob *j = data;
    j->result = mvmz_abuf_from_ogg(j->bytes, j->len, STREAM_SEC);
    free(j->bytes);
    j->bytes = NULL;
}

static void decode_done(JSContext *ctx, void *data, int cancelled)
{
    DecodeJob *j = data;
    free(j->bytes);
    if (cancelled) {
        if (j->result)
            mvmz_abuf_unref(j->result);
    } else {
        JSValue b = j->result ? wrap_buf(ctx, j->result) : JS_NULL;
        JSValue r = JS_Call(ctx, j->fn, JS_UNDEFINED, 1, &b);
        if (JS_IsException(r))
            mvmz_loop_report_exception(ctx);
        JS_FreeValue(ctx, r);
        JS_FreeValue(ctx, b);
        mvmz_loop_microtasks(ctx);
    }
    JS_FreeValue(ctx, j->fn);
    free(j);
}

static JSValue a_decode_async(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    size_t len;
    uint8_t *p = bytes_of(ctx, argv[0], &len);
    if (!JS_IsFunction(ctx, argv[1]))
        return JS_ThrowTypeError(ctx, "decodeAsync: no callback");
    DecodeJob *j = calloc(1, sizeof *j);
    if (!j)
        return JS_ThrowOutOfMemory(ctx);
    if (p && len) {
        j->bytes = malloc(len);
        if (!j->bytes) {
            free(j);
            return JS_ThrowOutOfMemory(ctx);
        }
        memcpy(j->bytes, p, len);
        j->len = len;
    }
    j->fn = JS_DupValue(ctx, argv[1]);
    mvmz_workers_submit(decode_run, decode_done, j);
    return JS_UNDEFINED;
}

static JSValue a_from_float(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    int64_t nch = 0;
    if (JS_GetLength(ctx, argv[0], &nch) || nch < 1)
        return JS_NULL;
    if (nch > 2)
        nch = 2;
    int64_t frames = (int64_t)num(ctx, argv[1]);
    int rate = (int)num(ctx, argv[2]);
    const float *ch[2];
    JSValue keep[2] = {JS_UNDEFINED, JS_UNDEFINED};
    for (int c = 0; c < nch; c++) {
        keep[c] = JS_GetPropertyUint32(ctx, argv[0], c);
        size_t len;
        uint8_t *p = bytes_of(ctx, keep[c], &len);
        if (!p || len < (size_t)frames * sizeof(float)) {
            JS_FreeValue(ctx, keep[0]);
            JS_FreeValue(ctx, keep[1]);
            return JS_NULL;
        }
        ch[c] = (const float *)p;
    }
    MvmzABuf *b = mvmz_abuf_from_float(ch, (int)nch, frames, rate);
    JS_FreeValue(ctx, keep[0]);
    JS_FreeValue(ctx, keep[1]);
    return wrap_buf(ctx, b);
}

static JSValue a_info(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    MvmzABuf *b = JS_GetOpaque(argv[0], g_buf_class);
    if (!b)
        return JS_NULL;
    int ch, rate;
    int64_t frames;
    mvmz_abuf_info(b, &ch, &frames, &rate);
    JSValue a = JS_NewArray(ctx);
    JS_SetPropertyUint32(ctx, a, 0, JS_NewInt32(ctx, ch));
    JS_SetPropertyUint32(ctx, a, 1, JS_NewInt64(ctx, frames));
    JS_SetPropertyUint32(ctx, a, 2, JS_NewInt32(ctx, rate));
    return a;
}


static JSValue a_read_channel(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    MvmzABuf *b = JS_GetOpaque(argv[0], g_buf_class);
    if (!b)
        return JS_NULL;
    int ch, rate;
    int64_t frames;
    mvmz_abuf_info(b, &ch, &frames, &rate);
    float *out = js_mallocz(ctx, (size_t)frames * sizeof(float) + 4);
    if (!out)
        return JS_EXCEPTION;
    mvmz_abuf_read_channel(b, (int)num(ctx, argv[1]), out, frames);
    JSValue ab = JS_NewArrayBuffer(ctx, (uint8_t *)out, (size_t)frames * sizeof(float), 0, ab_realloc, NULL, 0);
    if (JS_IsException(ab))
        return ab;
    JSValue r = JS_NewTypedArray(ctx, 1, &ab, JS_TYPED_ARRAY_FLOAT32);
    JS_FreeValue(ctx, ab);
    return r;
}

// vorbisOpen(bytes) -> stream or null; vorbisInfo(stream) -> [channels, rate];
// vorbisRead(stream, maxFrames) -> [Float32Array per channel] or null at the end;
// vorbisReadAsync(stream, maxFrames, fn(result)): the read on a worker thread (one at a time per
// stream: the job holds the stream object, so it cannot be finalized meanwhile)
static JSValue a_vorbis_open(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    size_t len;
    uint8_t *p = bytes_of(ctx, argv[0], &len);
    MvmzVorbis *v = p ? mvmz_vorbis_open(p, len) : NULL;
    if (!v)
        return JS_NULL;
    JSValue o = JS_NewObjectClass(ctx, g_vorbis_class);
    JS_SetOpaque(o, v);
    return o;
}

static JSValue a_vorbis_info(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    MvmzVorbis *v = JS_GetOpaque(argv[0], g_vorbis_class);
    if (!v)
        return JS_NULL;
    int ch, rate;
    mvmz_vorbis_info(v, &ch, &rate);
    JSValue a = JS_NewArray(ctx);
    JS_SetPropertyUint32(ctx, a, 0, JS_NewInt32(ctx, ch));
    JS_SetPropertyUint32(ctx, a, 1, JS_NewInt32(ctx, rate));
    return a;
}

static JSValue a_vorbis_read(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    MvmzVorbis *v = JS_GetOpaque(argv[0], g_vorbis_class);
    long max = (long)num(ctx, argv[1]);
    if (!v || max <= 0)
        return JS_NULL;
    if (max > 1 << 20)
        max = 1 << 20;
    int ch, rate;
    mvmz_vorbis_info(v, &ch, &rate);
    if (ch < 1 || ch > 8)
        return JS_NULL;
    float *out[8];
    for (int c = 0; c < ch; c++) {
        out[c] = js_malloc(ctx, max * sizeof(float) + 4);
        if (!out[c]) {
            for (int k = 0; k < c; k++)
                js_free(ctx, out[k]);
            return JS_EXCEPTION;
        }
    }
    long got = mvmz_vorbis_read(v, out, max);
    if (got <= 0) {
        for (int c = 0; c < ch; c++)
            js_free(ctx, out[c]);
        return JS_NULL;
    }
    JSValue a = JS_NewArray(ctx);
    for (int c = 0; c < ch; c++) {
        float *shrunk = js_realloc(ctx, out[c], got * sizeof(float) + 4);
        if (shrunk)
            out[c] = shrunk;
        JSValue ab = JS_NewArrayBuffer(ctx, (uint8_t *)out[c], got * sizeof(float), 0, ab_realloc, NULL, 0);
        JS_SetPropertyUint32(ctx, a, c, JS_NewTypedArray(ctx, 1, &ab, JS_TYPED_ARRAY_FLOAT32));
        JS_FreeValue(ctx, ab);
    }
    return a;
}

static void free_nothing(void *data)
{
    (void)data;
}

typedef struct {
    MvmzVorbis *v;
    JSValue stream, fn;
    long max, got;
    int ch;
    float *out[8];
} ReadJob;

// realloc-style ArrayBuffer callback (the compat API, cmake/quickjs-bellard-api.h.in) for memory
// from malloc (worker threads cannot use the JS allocator)
static void *ab_realloc_malloc(JSRuntime *rt, void *opaque, void *ptr, size_t size)
{
    if (!size) {
        free(ptr);
        return NULL;
    }
    return realloc(ptr, size);
}

static void read_run(void *data)
{
    ReadJob *j = data;
    j->got = mvmz_vorbis_read(j->v, j->out, j->max);
}

static void read_done(JSContext *ctx, void *data, int cancelled)
{
    ReadJob *j = data;
    JSValue res = JS_NULL;
    if (!cancelled && j->got > 0) {
        res = JS_NewArray(ctx);
        for (int c = 0; c < j->ch; c++) {
            float *shrunk = realloc(j->out[c], j->got * sizeof(float) + 4);
            if (shrunk)
                j->out[c] = shrunk;
            JSValue ab = JS_NewArrayBuffer(ctx, (uint8_t *)j->out[c], j->got * sizeof(float), 0, ab_realloc_malloc, NULL, 0);
            j->out[c] = NULL;   // the ArrayBuffer owns it now
            JS_SetPropertyUint32(ctx, res, c, JS_NewTypedArray(ctx, 1, &ab, JS_TYPED_ARRAY_FLOAT32));
            JS_FreeValue(ctx, ab);
        }
    }
    for (int c = 0; c < j->ch; c++)
        free(j->out[c]);
    if (!cancelled) {
        JSValue r = JS_Call(ctx, j->fn, JS_UNDEFINED, 1, &res);
        if (JS_IsException(r))
            mvmz_loop_report_exception(ctx);
        JS_FreeValue(ctx, r);
        mvmz_loop_microtasks(ctx);
    }
    JS_FreeValue(ctx, res);
    JS_FreeValue(ctx, j->fn);
    JS_FreeValue(ctx, j->stream);
    free(j);
}

static JSValue a_vorbis_read_async(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    MvmzVorbis *v = JS_GetOpaque(argv[0], g_vorbis_class);
    long max = (long)num(ctx, argv[1]);
    if (!JS_IsFunction(ctx, argv[2]))
        return JS_ThrowTypeError(ctx, "vorbisReadAsync: no callback");
    ReadJob *j = calloc(1, sizeof *j);
    if (!j)
        return JS_ThrowOutOfMemory(ctx);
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
    j->stream = JS_DupValue(ctx, argv[0]);
    j->fn = JS_DupValue(ctx, argv[2]);
    mvmz_workers_submit(j->v ? read_run : free_nothing, read_done, j);
    return JS_UNDEFINED;
}

// stats() -> {playing, nodes, buffers, frames, pcmBytes, peakL, peakR, limited}; reading resets the
// peaks; limited: output frames the limiter turned down so far
static JSValue a_stats(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    float peak[2];
    mvmz_audio_take_peak(peak);
    JSValue o = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, o, "playing", JS_NewInt32(ctx, mvmz_audio_stats.sources_playing));
    JS_SetPropertyStr(ctx, o, "nodes", JS_NewInt32(ctx, mvmz_audio_stats.nodes));
    JS_SetPropertyStr(ctx, o, "buffers", JS_NewInt32(ctx, mvmz_audio_stats.buffers));
    JS_SetPropertyStr(ctx, o, "frames", JS_NewFloat64(ctx, (double)mvmz_audio_stats.frames));
    JS_SetPropertyStr(ctx, o, "pcmBytes", JS_NewFloat64(ctx, (double)mvmz_audio_stats.pcm_bytes));
    JS_SetPropertyStr(ctx, o, "peakL", JS_NewFloat64(ctx, peak[0]));
    JS_SetPropertyStr(ctx, o, "limited", JS_NewInt32(ctx, mvmz_audio_limited));
    JS_SetPropertyStr(ctx, o, "peakR", JS_NewFloat64(ctx, peak[1]));
    return o;
}

static JSValue a_node(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    int type = (int)num(ctx, argv[0]);
    if (type < AN_SOURCE || type > AN_PASS)
        type = AN_PASS;
    MvmzANode *n = mvmz_anode_new(type, (int)num(ctx, argv[1]));
    if (!n)
        return JS_ThrowOutOfMemory(ctx);
    JSValue o = JS_NewObjectClass(ctx, g_node_class);
    JS_SetOpaque(o, n);
    return o;
}

static JSValue a_destination(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    MvmzANode *n = mvmz_anode_destination();
    JSValue o = JS_NewObjectClass(ctx, g_node_class);
    JS_SetOpaque(o, n);
    return o;
}

static JSValue a_connect(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    MvmzANode *a = node_arg(ctx, argv[0]), *b = node_arg(ctx, argv[1]);
    if (a && b)
        mvmz_anode_connect(a, b);
    return JS_UNDEFINED;
}

static JSValue a_disconnect(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    MvmzANode *a = node_arg(ctx, argv[0]), *b = argc > 1 ? node_arg(ctx, argv[1]) : NULL;
    if (a)
        mvmz_anode_disconnect(a, b);
    return JS_UNDEFINED;
}

static JSValue a_param(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    MvmzANode *n = node_arg(ctx, argv[0]);
    if (n)
        mvmz_aparam_event(n, (int)num(ctx, argv[1]), (int)num(ctx, argv[2]), num(ctx, argv[3]), num(ctx, argv[4]),
                          argc > 5 ? num(ctx, argv[5]) : 0);
    return JS_UNDEFINED;
}

static JSValue a_cancel(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    MvmzANode *n = node_arg(ctx, argv[0]);
    if (n)
        mvmz_aparam_cancel(n, (int)num(ctx, argv[1]), num(ctx, argv[2]));
    return JS_UNDEFINED;
}

static JSValue a_param_set(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    MvmzANode *n = node_arg(ctx, argv[0]);
    if (n)
        mvmz_aparam_set(n, (int)num(ctx, argv[1]), num(ctx, argv[2]));
    return JS_UNDEFINED;
}

static JSValue a_param_value(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    MvmzANode *n = node_arg(ctx, argv[0]);
    return JS_NewFloat64(ctx, n ? mvmz_aparam_value(n, (int)num(ctx, argv[1])) : 0);
}

static JSValue a_set_buffer(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    MvmzANode *n = node_arg(ctx, argv[0]);
    if (n)
        mvmz_asrc_set_buffer(n, JS_GetOpaque(argv[1], g_buf_class));
    return JS_UNDEFINED;
}

static JSValue a_set_loop(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    MvmzANode *n = node_arg(ctx, argv[0]);
    if (n)
        mvmz_asrc_set_loop(n, JS_ToBool(ctx, argv[1]) > 0, num(ctx, argv[2]), num(ctx, argv[3]));
    return JS_UNDEFINED;
}

static JSValue a_start(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    MvmzANode *n = node_arg(ctx, argv[0]);
    if (n)
        mvmz_asrc_start(n, num(ctx, argv[1]), num(ctx, argv[2]), num(ctx, argv[3]));
    return JS_UNDEFINED;
}

static JSValue a_stop(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    MvmzANode *n = node_arg(ctx, argv[0]);
    if (n)
        mvmz_asrc_stop(n, num(ctx, argv[1]));
    return JS_UNDEFINED;
}

static JSValue a_position(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    MvmzANode *n = node_arg(ctx, argv[0]);
    return JS_NewFloat64(ctx, n ? mvmz_asrc_position(n) : -1);
}

static JSValue a_time(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    return JS_NewFloat64(ctx, mvmz_audio_time());
}

static JSValue a_set_ended(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    JS_FreeValue(ctx, g_ended_fn);
    g_ended_fn = JS_DupValue(ctx, argv[0]);
    return JS_UNDEFINED;
}

static JSValue a_set_master(JSContext *ctx, JSValueConst this_val, int argc, JSValueConst *argv)
{
    mvmz_audio_set_master(num(ctx, argv[0]));
    return JS_UNDEFINED;
}

void mvmz_audio_install(JSContext *ctx, JSValue host)
{
    JSRuntime *rt = JS_GetRuntime(ctx);
    if (!g_buf_class) {
        JS_NewClassID(rt, &g_buf_class);
        JS_NewClassID(rt, &g_node_class);
        JS_NewClassID(rt, &g_vorbis_class);
    }
    if (!JS_IsRegisteredClass(rt, g_buf_class)) {
        JS_NewClass(rt, g_buf_class, &k_buf_def);
        JS_NewClass(rt, g_node_class, &k_node_def);
        JS_NewClass(rt, g_vorbis_class, &k_vorbis_def);
    }
    JSValue o = JS_NewObject(ctx);
    static const struct {
        const char *name;
        JSCFunction *fn;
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
        JS_SetPropertyStr(ctx, o, fns[i].name, JS_NewCFunction(ctx, fns[i].fn, fns[i].name, fns[i].n));
    JS_SetPropertyStr(ctx, host, "audio", o);
}

void mvmz_audio_set_device(int on)
{
    g_device = on;
}

void mvmz_audio_js_pump(JSContext *ctx, double now_sec)
{
    if (!g_device)
        mvmz_audio_pump_to(now_sec);
    int ids[64];
    int n;
    while ((n = mvmz_audio_take_ended(ids, 64)) > 0) {
        if (!JS_IsFunction(ctx, g_ended_fn))
            continue;
        JSValue a = JS_NewArray(ctx);
        for (int i = 0; i < n; i++)
            JS_SetPropertyUint32(ctx, a, i, JS_NewInt32(ctx, ids[i]));
        JSValue r = JS_Call(ctx, g_ended_fn, JS_UNDEFINED, 1, &a);
        JS_FreeValue(ctx, a);
        if (JS_IsException(r))
            mvmz_loop_report_exception(ctx);
        JS_FreeValue(ctx, r);
        mvmz_loop_microtasks(ctx);
    }
}

void mvmz_audio_js_free(JSContext *ctx)
{
    JS_FreeValue(ctx, g_ended_fn);
    g_ended_fn = JS_UNDEFINED;
    mvmz_audio_close_sink();
}
