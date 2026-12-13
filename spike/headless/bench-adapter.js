// Headless bench mode (MVMZ_HEADLESS_BENCH=<script>, e.g. tools/bench/mz-bench.js): the test API that
// mz-bench.js uses, on the headless host. performance.now() is virtual here (1/60 s per frame), so
// the bench gets the real clock from the host. Engine-neutral: the QuickJS and JavaScriptCore
// headless hosts load the same harness files, so both run identical JS.
(() => {
  'use strict';
  const H = globalThis.__host;
  globalThis.__mvmzTest = {
    realNow: () => H.realNow(),
    glTime: () => 0,            // no time in GL measured here
    exit: (code) => H.exit(code | 0),
    log: (s) => H.log(String(s)),
    // each measured frame's update and render ms, for the full-frame figure (spike/fullframe.c)
    frame: H.benchFrame ? (phase, u, r) => H.benchFrame(String(phase), +u, +r) : undefined,
  };
  // JSC's console prints nothing without a client: both engines log through the host
  const out = (...a) => H.log(a.map(String).join(' '));
  globalThis.console = { log: out, info: out, warn: out, error: out, debug: out, trace: out };
})();
