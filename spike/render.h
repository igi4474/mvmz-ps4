#pragma once
#include "spike/headless.h"

#ifdef MVMZ_JS_JSC   // compiled for JSC too (jsc_trial), next to the QuickJS one
#define render_renderer render_jsc_renderer
#endif

// The real-GL renderer for headless_run (WebGL binding + stb_image decoding).
// shot_dir may be NULL (no screenshots).
const HeadlessRenderer *render_renderer(const char *shot_dir);
