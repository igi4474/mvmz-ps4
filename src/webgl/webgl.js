// Prelude 9/11 (part 2): the native WebGL binding (src/webgl/webgl.c) gets the WebGL 1 constants,
// and canvases hand out contexts. WebGL 2 is not offered (Piglet is GLES2): MZ falls back to 1.
(() => {
  'use strict';
  const I = globalThis.__mvmzI, G = I.G;
  const W = G.WebGLRenderingContext;
  for (const [k, v] of Object.entries(I.webgl1.consts)) {
    Object.defineProperty(W.prototype, k, { value: v, enumerable: true });
    Object.defineProperty(W, k, { value: v, enumerable: true });
  }
  const missing = I.webgl1.methods.filter((m) => typeof W.prototype[m] !== 'function');
  if (missing.length) I.log('webgl: methods missing from the binding: ' + missing.join(', '));
  const factory = { kind: 'webgl', create: (canvas, attrs) => new W(canvas, attrs) };
  I.contextFactories.webgl = factory;
  I.contextFactories['experimental-webgl'] = factory;
  delete G.WebGL2RenderingContext;   // absent, not undefined: libraries test 'WebGL2RenderingContext' in window
  G.WebGLContextEvent = class WebGLContextEvent extends G.Event { constructor(t, i) { super(t, i); this.statusMessage = (i && i.statusMessage) || ''; } };
})();
