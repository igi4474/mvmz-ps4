// The engine table (engine.h) of the engine this file is compiled with: mvmz_runtime has the
// QuickJS one, the JSC objects (spike/CMakeLists.txt, jsc_runtime) the JSC one, whose functions
// are the renamed copies (runtime.h, audio_js.h, webgl.h).
//
// SPDX-License-Identifier: GPL-3.0-or-later
#include "js/engine.h"

#include "audio/audio_js.h"
#include "webgl/webgl.h"

#ifdef MVMZ_JS_JSC
int mjs_jsc_jit_available(void);   // mvmz_js_jsc.cpp

const MvmzEngine mvmz_engine_jsc = {
    "JavaScriptCore",
#else
const MvmzEngine mvmz_engine_quickjs = {
    "QuickJS",
#endif
    mvmz_runtime_run,
    mvmz_runtime_pause_clock,
    mvmz_runtime_set_max_updates,
    mvmz_runtime_set_gc_policy,
    mvmz_audio_set_device,
    mvmz_webgl_present_ex,
    mvmz_webgl_shown_frame,
    mvmz_webgl_set_time,
    mvmz_webgl_set_upload_log,
#ifdef MVMZ_JS_JSC
    mjs_jsc_jit_available,
#else
    0,
#endif
};
