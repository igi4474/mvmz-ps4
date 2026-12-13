#pragma once
// The Web Audio engine (DESIGN 5.5): a node graph rendered in 128-frame blocks at 48 kHz, stereo.
// The JS objects (src/audio/webaudio.js) drive it through host.audio (src/audio/audio_js.c).
// All state is behind one mutex: the JS thread edits the graph, the audio thread (PS4: the SDL
// callback) or the frame pump (PC, no device) renders.
#include <stddef.h>
#include <stdint.h>

#define MVMZ_AUDIO_RATE 48000
#define MVMZ_AUDIO_BLOCK 128

enum { AN_DEST, AN_SOURCE, AN_GAIN, AN_PANNER, AN_STEREO_PANNER, AN_PASS };
enum { AP_SET, AP_LINEAR, AP_EXP, AP_TARGET };

typedef struct MvmzABuf MvmzABuf;
typedef struct MvmzANode MvmzANode;

// ---- buffers (refcounted)
// Ogg Vorbis bytes -> buffer. Long sounds (> stream_sec) keep the compressed data and decode
// while playing; short ones are decoded now. NULL if the data is not Ogg Vorbis.
MvmzABuf *mvmz_abuf_from_ogg(const uint8_t *data, size_t len, double stream_sec);
// Float channel data (planar) -> buffer (16-bit inside).
MvmzABuf *mvmz_abuf_from_float(const float *const *ch, int channels, int64_t frames, int rate);
void mvmz_abuf_info(const MvmzABuf *b, int *channels, int64_t *frames, int *rate);
// memory the buffer holds (16-bit PCM, or the Ogg data of a streamed one)
size_t mvmz_abuf_bytes(const MvmzABuf *b);
// Decodes channel c into out (frames floats). Streamed buffers are decoded for this.
int mvmz_abuf_read_channel(MvmzABuf *b, int c, float *out, int64_t frames);
void mvmz_abuf_ref(MvmzABuf *b);
void mvmz_abuf_unref(MvmzABuf *b);

// ---- a plain Ogg Vorbis stream decoder (stbvorbis substitute, src/dom/boot.js)
typedef struct MvmzVorbis MvmzVorbis;
MvmzVorbis *mvmz_vorbis_open(const uint8_t *data, size_t len);   // copies the data; NULL if not Vorbis
void mvmz_vorbis_info(const MvmzVorbis *v, int *channels, int *rate);
// Decodes up to max frames into out[c] (planar, channels from info). Returns frames, 0 at the end.
long mvmz_vorbis_read(MvmzVorbis *v, float **out, long max);
void mvmz_vorbis_close(MvmzVorbis *v);

// ---- nodes (refcounted: the JS object holds one reference, each connection one)
MvmzANode *mvmz_anode_new(int type, int js_id);
MvmzANode *mvmz_anode_destination(void);
void mvmz_anode_unref(MvmzANode *n);
void mvmz_anode_connect(MvmzANode *from, MvmzANode *to);
void mvmz_anode_disconnect(MvmzANode *from, MvmzANode *to);   // to NULL: every connection
// Parameters: source 0 playbackRate, 1 detune; gain 0 gain; panner 0-2 position x/y/z;
// stereo panner 0 pan.
void mvmz_aparam_event(MvmzANode *n, int p, int type, double time, double value, double tc);
void mvmz_aparam_cancel(MvmzANode *n, int p, double time);
void mvmz_aparam_set(MvmzANode *n, int p, double value);   // the .value setter
double mvmz_aparam_value(MvmzANode *n, int p);
// Sources
void mvmz_asrc_set_buffer(MvmzANode *n, MvmzABuf *b);
void mvmz_asrc_set_loop(MvmzANode *n, int loop, double start, double end);
void mvmz_asrc_start(MvmzANode *n, double when, double offset, double duration);   // duration < 0: all
void mvmz_asrc_stop(MvmzANode *n, double when);
// Position of a playing source in buffer seconds (for HTMLAudioElement.currentTime), -1 if not started.
double mvmz_asrc_position(MvmzANode *n);

// ---- context
double mvmz_audio_time(void);   // currentTime (seconds)
void mvmz_audio_set_master(double gain);   // PS4 volume menu, focus loss
// Renders interleaved stereo 16-bit frames. Any thread.
void mvmz_audio_render(int16_t *out, int frames);
// JS ids of sources that ended since the last call (up to max). Returns the count.
int mvmz_audio_take_ended(int *ids, int max);
// No output device (PC): mvmz_audio_pump renders up to the clock, into a WAV file if
// MVMZ_AUDIO_WAV is set.
void mvmz_audio_pump_to(double seconds);
void mvmz_audio_close_sink(void);

typedef struct {
    int sources_playing, nodes, buffers;
    double render_ms;
    int64_t frames;
    size_t pcm_bytes;
    float peak[2];   // largest |sample| per channel of the output since the last mvmz_audio_take_peak
    float stats_peak;   // largest |sample| of the output since the last STATS line (mvmz_audio_take_stats_peak)
    int64_t clipped;    // output samples beyond full scale after the limiter (cut off; running total)
    // counters (running totals; the stats line reports differences)
    int decodes;                    // Ogg decodes (worker threads; read_channel: JS thread): sounds, stbvorbis chunks
    double decode_ms, decode_max_ms;   // their time; the longest single one (since the last snapshot)
    double stream_ms;               // streamed sounds decoded while playing (audio thread, in render_ms)
    int render_calls, render_late;  // mvmz_audio_render calls; late: took longer than the audio they made
    double render_max_ms;           // the longest call (since the last snapshot)
} MvmzAudioStats;
extern MvmzAudioStats mvmz_audio_stats;
// A consistent copy of the counters (the audio thread updates them); resets the two maxima.
void mvmz_audio_stats_snapshot(MvmzAudioStats *out);
// Reads and resets the output peaks (tests, the PS4 overlay).
void mvmz_audio_take_peak(float peak[2]);
float mvmz_audio_take_stats_peak(void);   // reads and resets the STATS line's output peak
extern int mvmz_audio_limited;   // output frames the limiter turned down (running total)
