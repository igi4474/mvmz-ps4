// Headless spike, render mode: the native WebGL binding (src/webgl) is already installed by the
// host; this adds the WebGL 1 constants to it and maps the counters the scenario reports
// (__stats.gl/draws/uploadPx) to the native ones.
(() => {
  'use strict';
  const G = globalThis, C = G.__WEBGL1.consts, H = G.__host, stats = G.__stats;
  const W = G.WebGLRenderingContext;
  for (const [k, v] of Object.entries(C)) {
    Object.defineProperty(W.prototype, k, { value: v, enumerable: true });
    Object.defineProperty(W, k, { value: v, enumerable: true });
  }
  const missing = G.__WEBGL1.methods.filter((m) => typeof W.prototype[m] !== 'function');
  if (missing.length) H.log('webgl-native: methods missing from the binding: ' + missing.join(', '));
  const at = (i) => ({ enumerable: true, configurable: true, get: () => H.glStats()[i], set() {} });
  Object.defineProperties(stats, { gl: at(0), draws: at(1), uploadPx: at(2), decoded: at(3), decodeMs: at(4), glMs: at(5), gpuMs: at(6), reallocs: at(7), reallocBytes: at(8) });
})();
