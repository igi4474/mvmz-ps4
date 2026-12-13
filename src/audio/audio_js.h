#pragma once
#include "js/mvmz_js.h"

#ifdef MVMZ_JS_JSC   // the JSC copy links next to the QuickJS one (the app with both engines)
#define mvmz_audio_install mvmz_audio_jsc_install
#define mvmz_audio_set_device mvmz_audio_jsc_set_device
#define mvmz_audio_js_pump mvmz_audio_jsc_pump
#define mvmz_audio_js_free mvmz_audio_jsc_free
#endif

// host.audio (see audio_js.c) on top of the mixer (mixer.h).
void mvmz_audio_install(mjs_ctx *ctx, mjs_val host);
// 1 when a platform device pulls mvmz_audio_render itself (PS4); else the pump renders (PC).
void mvmz_audio_set_device(int on);
// Once per frame on the JS thread: renders up to now_sec when there is no device, then hands
// the sources that ended to JS (their 'ended' events).
void mvmz_audio_js_pump(mjs_ctx *ctx, double now_sec);
void mvmz_audio_js_free(mjs_ctx *ctx);
