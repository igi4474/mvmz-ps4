#pragma once
// Background music for the game picker, generated (no recording, no licence): a slow ambient
// piece in D major. Warm detuned pads through a drifting low-pass filter, a soft sub bass, FM
// bells wandering over the pentatonic scale, a stereo echo and a small Freeverb-style reverb.
// Never repeats exactly (the bell line is random). 48 kHz stereo float.

void ui_music_init(unsigned seed);
// Fades the output gain to `gain` over `seconds` (start: 0 -> 1 over 3 s; launching a game: -> 0).
void ui_music_fade(float gain, float seconds);
float ui_music_gain(void);   // current gain (0 when faded out)
// Adds frames of interleaved stereo to out (does not clear it).
void ui_music_render(float *out, int frames);
