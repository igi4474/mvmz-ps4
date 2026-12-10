// Prelude 5/11: Canvas 2D, a stand-in until Phase 3 (pixman + FreeType, DESIGN 5.3): keeps the
// state games read back and returns plausible text metrics, but draws nothing.
(() => {
  'use strict';
  const I = globalThis.__mvmzI, G = I.G;
  const fontSize = new Map();
  const sizeOf = (font) => {
    let s = fontSize.get(font);
    if (s === undefined) { const m = /(\d+(?:\.\d+)?)px/.exec(font); s = m ? +m[1] : 10; fontSize.set(font, s); }
    return s;
  };
  class CanvasGradient { addColorStop() {} }
  class CanvasPattern { setTransform() {} }
  class ImageData {
    constructor(a, b, c) {
      if (a instanceof Uint8ClampedArray) { this.data = a; this.width = b; this.height = c || a.length / 4 / b; }
      else { this.width = a >>> 0; this.height = b >>> 0; this.data = new Uint8ClampedArray(this.width * this.height * 4); }
      this.colorSpace = 'srgb';
    }
  }
  class TextMetrics {
    constructor(text, s) {
      let w = 0;
      for (let i = 0; i < text.length; i++) w += text.charCodeAt(i) > 0x2e80 ? s : s * 0.55;
      this.width = w;
      this.actualBoundingBoxLeft = 0; this.actualBoundingBoxRight = w;
      this.actualBoundingBoxAscent = s * 0.8; this.actualBoundingBoxDescent = s * 0.2;
      this.fontBoundingBoxAscent = s * 0.9; this.fontBoundingBoxDescent = s * 0.25;
    }
  }
  const STATE = ['fillStyle', 'strokeStyle', 'font', 'globalAlpha', 'globalCompositeOperation', 'lineWidth', 'lineCap', 'lineJoin',
    'miterLimit', 'textAlign', 'textBaseline', 'shadowColor', 'shadowBlur', 'shadowOffsetX', 'shadowOffsetY', 'imageSmoothingEnabled', 'filter', 'direction'];
  class CanvasRenderingContext2D {
    constructor(canvas) { this.canvas = canvas; this._stack = []; this._reset(); }
    _reset() {
      Object.assign(this, { fillStyle: '#000000', strokeStyle: '#000000', font: '10px sans-serif', globalAlpha: 1,
        globalCompositeOperation: 'source-over', lineWidth: 1, lineCap: 'butt', lineJoin: 'miter', miterLimit: 10,
        textAlign: 'start', textBaseline: 'alphabetic', shadowColor: 'rgba(0, 0, 0, 0)', shadowBlur: 0, shadowOffsetX: 0,
        shadowOffsetY: 0, imageSmoothingEnabled: true, imageSmoothingQuality: 'low', filter: 'none', direction: 'ltr', lineDashOffset: 0 });
      this._stack.length = 0; this._dash = [];
    }
    _resize() { this._reset(); }
    measureText(text) { return new TextMetrics(String(text), sizeOf(this.font)); }
    getImageData(x, y, w, h) { return new ImageData(Math.abs(w) | 0, Math.abs(h) | 0); }
    createImageData(w, h) { return typeof w === 'object' ? new ImageData(w.width, w.height) : new ImageData(Math.abs(w) | 0, Math.abs(h) | 0); }
    putImageData() {}
    createLinearGradient() { return new CanvasGradient(); }
    createRadialGradient() { return new CanvasGradient(); }
    createConicGradient() { return new CanvasGradient(); }
    createPattern() { return new CanvasPattern(); }
    save() { this._stack.push(STATE.map((k) => this[k])); }
    restore() { const s = this._stack.pop(); if (s) STATE.forEach((k, i) => { this[k] = s[i]; }); }
    isPointInPath() { return false; } isPointInStroke() { return false; }
    getTransform() { return { a: 1, b: 0, c: 0, d: 1, e: 0, f: 0, is2D: true, isIdentity: true }; }
    setLineDash(d) { this._dash = Array.from(d || []); }
    getLineDash() { return this._dash.slice(); }
    getContextAttributes() { return { alpha: true, desynchronized: false, colorSpace: 'srgb', willReadFrequently: false }; }
  }
  for (const m of ['fillRect', 'clearRect', 'strokeRect', 'drawImage', 'fillText', 'strokeText', 'beginPath', 'closePath',
    'moveTo', 'lineTo', 'arc', 'arcTo', 'rect', 'roundRect', 'ellipse', 'quadraticCurveTo', 'bezierCurveTo', 'fill', 'stroke',
    'clip', 'setTransform', 'resetTransform', 'transform', 'translate', 'scale', 'rotate', 'reset', 'drawFocusIfNeeded']) {
    CanvasRenderingContext2D.prototype[m] = function () {};
  }
  G.CanvasRenderingContext2D = CanvasRenderingContext2D; G.CanvasGradient = CanvasGradient; G.CanvasPattern = CanvasPattern;
  G.ImageData = ImageData; G.TextMetrics = TextMetrics;
  G.Path2D = class Path2D { addPath() {} };
  for (const m of ['moveTo', 'lineTo', 'arc', 'arcTo', 'rect', 'roundRect', 'ellipse', 'quadraticCurveTo', 'bezierCurveTo', 'closePath']) G.Path2D.prototype[m] = function () {};
  I.contextFactories['2d'] = { kind: '2d', create: (canvas) => new CanvasRenderingContext2D(canvas) };
  G.OffscreenCanvas = class OffscreenCanvas {
    constructor(w, h) { const c = G.document.createElement('canvas'); c.width = w; c.height = h; this._c = c; }
    get width() { return this._c.width; } set width(v) { this._c.width = v; }
    get height() { return this._c.height; } set height(v) { this._c.height = v; }
    getContext(k, a) { return this._c.getContext(k, a); }
  };
})();
