#pragma once
#include "quickjs.h"

// host.audio (see audio_js.c) on top of the mixer (mixer.h).
void mvmz_audio_install(JSContext *ctx, JSValue host);
// 1 when a platform device pulls mvmz_audio_render itself (PS4); else the pump renders (PC).
void mvmz_audio_set_device(int on);
// Once per frame on the JS thread: renders up to now_sec when there is no device, then hands
// the sources that ended to JS (their 'ended' events).
void mvmz_audio_js_pump(JSContext *ctx, double now_sec);
void mvmz_audio_js_free(JSContext *ctx);
