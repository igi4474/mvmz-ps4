#pragma once
#include "spike/headless.h"

// The real-GL renderer for headless_run (WebGL binding + stb_image decoding).
// shot_dir may be NULL (no screenshots).
const HeadlessRenderer *render_renderer(const char *shot_dir);
