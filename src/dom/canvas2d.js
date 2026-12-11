// Prelude 5/11: Canvas 2D (DESIGN 5.3). The context's state lives here; pixels and drawing are
// native (src/canvas/c2d.c, host.c2d) on pixman + FreeType. Each canvas shares a Float64Array of
// drawing state with its native surface (layout S_* in c2d.h), kept current by the setters, so
// draw calls pass only their own arguments. Paths are flattened here into device-space polygons;
// strokes become unions of quads, joins and caps, filled natively with the nonzero rule.
(() => {
  'use strict';
  const I = globalThis.__mvmzI, G = I.G, C = I.H.c2d;
  const S_A = 0, S_B = 1, S_C = 2, S_D = 3, S_E = 4, S_F = 5, S_ALPHA = 6, S_OP = 7, S_SMOOTH = 8, S_FILL = 9, S_STROKE = 10,
    S_LINEW = 11, S_JOIN = 12, S_CLIP = 13, S_CX0 = 14, S_CY0 = 15, S_CX1 = 16, S_CY1 = 17, S_ALIGN = 18, S_BASE = 19,
    S_FONT = 20, S_COUNT = 21;
  const OPS = ['source-over', 'source-in', 'source-out', 'source-atop', 'destination-over', 'destination-in', 'destination-out',
    'destination-atop', 'lighter', 'copy', 'xor', 'multiply', 'screen', 'overlay', 'darken', 'lighten', 'color-dodge', 'color-burn',
    'hard-light', 'soft-light', 'difference', 'exclusion', 'hue', 'saturation', 'color', 'luminosity'];
  const OPI = new Map(OPS.map((o, i) => [o, i]));
  const JOINS = { miter: 0, round: 1, bevel: 2 };
  const BASELINES = { alphabetic: 0, top: 1, hanging: 2, middle: 3, ideographic: 4, bottom: 5 };
  const TAU = Math.PI * 2;
  const domError = (name, msg) => { const D = G.DOMException; return D ? new D(msg, name) : Object.assign(new Error(msg), { name }); };

  // ---------------------------------------------------------------- CSS colours
  const NAMED = Object.create(null);
  ('aliceblue:f0f8ff,antiquewhite:faebd7,aqua:00ffff,aquamarine:7fffd4,azure:f0ffff,beige:f5f5dc,bisque:ffe4c4,black:000000,' +
   'blanchedalmond:ffebcd,blue:0000ff,blueviolet:8a2be2,brown:a52a2a,burlywood:deb887,cadetblue:5f9ea0,chartreuse:7fff00,' +
   'chocolate:d2691e,coral:ff7f50,cornflowerblue:6495ed,cornsilk:fff8dc,crimson:dc143c,cyan:00ffff,darkblue:00008b,darkcyan:008b8b,' +
   'darkgoldenrod:b8860b,darkgray:a9a9a9,darkgreen:006400,darkgrey:a9a9a9,darkkhaki:bdb76b,darkmagenta:8b008b,darkolivegreen:556b2f,' +
   'darkorange:ff8c00,darkorchid:9932cc,darkred:8b0000,darksalmon:e9967a,darkseagreen:8fbc8f,darkslateblue:483d8b,darkslategray:2f4f4f,' +
   'darkslategrey:2f4f4f,darkturquoise:00ced1,darkviolet:9400d3,deeppink:ff1493,deepskyblue:00bfff,dimgray:696969,dimgrey:696969,' +
   'dodgerblue:1e90ff,firebrick:b22222,floralwhite:fffaf0,forestgreen:228b22,fuchsia:ff00ff,gainsboro:dcdcdc,ghostwhite:f8f8ff,' +
   'gold:ffd700,goldenrod:daa520,gray:808080,green:008000,greenyellow:adff2f,grey:808080,honeydew:f0fff0,hotpink:ff69b4,' +
   'indianred:cd5c5c,indigo:4b0082,ivory:fffff0,khaki:f0e68c,lavender:e6e6fa,lavenderblush:fff0f5,lawngreen:7cfc00,' +
   'lemonchiffon:fffacd,lightblue:add8e6,lightcoral:f08080,lightcyan:e0ffff,lightgoldenrodyellow:fafad2,lightgray:d3d3d3,' +
   'lightgreen:90ee90,lightgrey:d3d3d3,lightpink:ffb6c1,lightsalmon:ffa07a,lightseagreen:20b2aa,lightskyblue:87cefa,' +
   'lightslategray:778899,lightslategrey:778899,lightsteelblue:b0c4de,lightyellow:ffffe0,lime:00ff00,limegreen:32cd32,linen:faf0e6,' +
   'magenta:ff00ff,maroon:800000,mediumaquamarine:66cdaa,mediumblue:0000cd,mediumorchid:ba55d3,mediumpurple:9370db,' +
   'mediumseagreen:3cb371,mediumslateblue:7b68ee,mediumspringgreen:00fa9a,mediumturquoise:48d1cc,mediumvioletred:c71585,' +
   'midnightblue:191970,mintcream:f5fffa,mistyrose:ffe4e1,moccasin:ffe4b5,navajowhite:ffdead,navy:000080,oldlace:fdf5e6,olive:808000,' +
   'olivedrab:6b8e23,orange:ffa500,orangered:ff4500,orchid:da70d6,palegoldenrod:eee8aa,palegreen:98fb98,paleturquoise:afeeee,' +
   'palevioletred:db7093,papayawhip:ffefd5,peachpuff:ffdab9,peru:cd853f,pink:ffc0cb,plum:dda0dd,powderblue:b0e0e6,purple:800080,' +
   'rebeccapurple:663399,red:ff0000,rosybrown:bc8f8f,royalblue:4169e1,saddlebrown:8b4513,salmon:fa8072,sandybrown:f4a460,' +
   'seagreen:2e8b57,seashell:fff5ee,sienna:a0522d,silver:c0c0c0,skyblue:87ceeb,slateblue:6a5acd,slategray:708090,slategrey:708090,' +
   'snow:fffafa,springgreen:00ff7f,steelblue:4682b4,tan:d2b48c,teal:008080,thistle:d8bfd8,tomato:ff6347,turquoise:40e0d0,' +
   'violet:ee82ee,wheat:f5deb3,white:ffffff,whitesmoke:f5f5f5,yellow:ffff00,yellowgreen:9acd32').split(',').forEach((e) => {
    const [n, h] = e.split(':'); NAMED[n] = parseInt(h, 16);
  });
  const clamp8 = (v) => (v < 0 ? 0 : v > 255 ? 255 : Math.round(v));
  // alpha as Chrome prints it: the shortest decimal that maps back to the same 8-bit value
  const alphaText = (a8) => { for (let k = 1; k < 6; k++) { const s = (a8 / 255).toFixed(k); if (Math.round(+s * 255) === a8) return String(+s); } return String(a8 / 255); };
  const hex2 = (v) => (v < 16 ? '0' : '') + v.toString(16);
  function component(t, pct255) {
    t = t.trim();
    if (t.endsWith('%')) { const v = parseFloat(t); return isFinite(v) ? v * pct255 / 100 : NaN; }
    return t === 'none' ? 0 : parseFloat(t);
  }
  function hslToRgb(h, s, l) {
    h = ((h % 360) + 360) % 360 / 360; s = Math.min(1, Math.max(0, s)); l = Math.min(1, Math.max(0, l));
    const q = l <= 0.5 ? l * (s + 1) : l + s - l * s, p = l * 2 - q;
    const f = (t) => { t = t < 0 ? t + 1 : t > 1 ? t - 1 : t; return t * 6 < 1 ? p + (q - p) * t * 6 : t * 2 < 1 ? q : t * 3 < 2 ? p + (q - p) * (2 / 3 - t) * 6 : p; };
    return [f(h + 1 / 3) * 255, f(h) * 255, f(h - 1 / 3) * 255];
  }
  // -> {v: r<<24|g<<16|b<<8|a (unsigned), css} or null
  function parseColorRaw(str) {
    let s = str.trim().toLowerCase(), r, g, b, a = 255, m;
    if (s[0] === '#') {
      const h = s.slice(1);
      if (!/^[0-9a-f]+$/.test(h)) return null;
      if (h.length === 3 || h.length === 4) {
        r = parseInt(h[0] + h[0], 16); g = parseInt(h[1] + h[1], 16); b = parseInt(h[2] + h[2], 16);
        if (h.length === 4) a = parseInt(h[3] + h[3], 16);
      } else if (h.length === 6 || h.length === 8) {
        r = parseInt(h.slice(0, 2), 16); g = parseInt(h.slice(2, 4), 16); b = parseInt(h.slice(4, 6), 16);
        if (h.length === 8) a = parseInt(h.slice(6, 8), 16);
      } else return null;
    } else if ((m = /^(rgba?|hsla?)\(\s*([^)]*)\)$/.exec(s))) {
      let parts = m[2].includes(',') ? m[2].split(',') : m[2].replace(/\s*\/\s*/, ' / ').split(/\s+/);
      let alpha = null;
      const slash = parts.indexOf('/');
      if (slash >= 0) { alpha = parts[slash + 1]; parts = parts.slice(0, slash); } else if (parts.length === 4) { alpha = parts[3]; parts = parts.slice(0, 3); }
      if (parts.length !== 3) return null;
      if (m[1][0] === 'r') {
        [r, g, b] = parts.map((t) => component(t, 255));
      } else {
        const h = parseFloat(parts[0]) * (/turn$/.test(parts[0]) ? 360 : /rad$/.test(parts[0]) ? 180 / Math.PI : 1);
        [r, g, b] = hslToRgb(h, component(parts[1], 1) / 1, component(parts[2], 1) / 1);
        if (!parts[1].trim().endsWith('%') && !isNaN(r)) { /* bare numbers are not valid in legacy hsl() */ }
      }
      if (alpha !== null) { const av = component(alpha, 1); if (isNaN(av)) return null; a = clamp8(Math.min(1, Math.max(0, av)) * 255); }
      if ([r, g, b].some((v) => typeof v !== 'number' || isNaN(v))) return null;
      r = clamp8(r); g = clamp8(g); b = clamp8(b);
    } else if (s === 'transparent') { r = g = b = 0; a = 0; }
    else if (s === 'currentcolor') { r = g = b = 0; }
    else if (s in NAMED) { const v = NAMED[s]; r = v >> 16; g = (v >> 8) & 255; b = v & 255; }
    else return null;
    const css = a === 255 ? '#' + hex2(r) + hex2(g) + hex2(b) : 'rgba(' + r + ', ' + g + ', ' + b + ', ' + alphaText(a) + ')';
    return { v: ((r << 24) >>> 0) + (g << 16) + (b << 8) + a, css };
  }
  const colorCache = new Map();
  function parseColor(str) {
    let c = colorCache.get(str);
    if (c === undefined) {
      c = parseColorRaw(String(str));
      if (colorCache.size > 4096) colorCache.clear();
      colorCache.set(str, c);
    }
    return c;
  }
  I.parseCssColor = parseColor;

  // ---------------------------------------------------------------- CSS fonts
  const UNIT = { px: 1, pt: 4 / 3, pc: 16, in: 96, cm: 96 / 2.54, mm: 96 / 25.4, q: 96 / 101.6, em: 10, rem: 16, '%': 0.1, ex: 5, ch: 5 };
  const SIZE_KW = { 'xx-small': 9, 'x-small': 10, small: 13, medium: 16, large: 18, 'x-large': 24, 'xx-large': 32, 'xxx-large': 48 };
  const fontCache = new Map();
  function parseFont(str) {
    let f = fontCache.get(str);
    if (f !== undefined) return f;
    f = null;
    const s = String(str).trim();
    const m = /^((?:[a-z0-9-]+\s+)*?)(\d*\.?\d+(?:e[+-]?\d+)?)(px|pt|pc|in|cm|mm|q|em|rem|%|ex|ch)?(?:\s*\/\s*[^\s]+)?\s+(.+)$/i.exec(s) ||
      /^((?:[a-z0-9-]+\s+)*?)(xx-small|x-small|small|medium|large|x-large|xx-large|xxx-large)()(?:\s*\/\s*[^\s]+)?\s+(.+)$/i.exec(s);
    if (m && (m[3] || m[2] === '0' || SIZE_KW[m[2].toLowerCase()])) {
      let weight = 400, italic = false, ok = true;
      for (const t of m[1].trim().toLowerCase().split(/\s+/).filter(Boolean)) {
        if (t === 'bold' || t === 'bolder') weight = 700;
        else if (t === 'lighter') weight = 300;
        else if (/^\d+$/.test(t)) { weight = +t; if (weight < 1 || weight > 1000) ok = false; }
        else if (t === 'italic' || t === 'oblique') italic = true;
        else if (!/^(normal|small-caps|(ultra-|extra-|semi-)?(condensed|expanded))$/.test(t)) ok = false;
      }
      const px = SIZE_KW[m[2].toLowerCase()] || parseFloat(m[2]) * UNIT[(m[3] || 'px').toLowerCase()];
      if (ok && isFinite(px) && px >= 0) {
        const families = m[4].trim();
        f = { css: s, families, px, weight, italic, id: C.font(families, px, weight, italic) };
      }
    }
    if (fontCache.size > 2048) fontCache.clear();
    fontCache.set(str, f);
    return f;
  }
  I.parseCssFont = parseFont;
  I.fontsChanged = () => { measureCache.clear(); };   // after a face is added (ids re-resolve natively)
  const measureCache = new Map();

  // ---------------------------------------------------------------- objects
  class CanvasGradient {
    constructor(kind, coords) { this._k = kind; this._c = coords; this._s = []; }
    addColorStop(offset, color) {
      offset = +offset;
      if (!(offset >= 0 && offset <= 1)) throw domError('IndexSizeError', "Failed to execute 'addColorStop' on 'CanvasGradient': The provided value (" + offset + ') is outside the range (0.0, 1.0).');
      const c = parseColor(color);
      if (!c) throw domError('SyntaxError', "Failed to execute 'addColorStop' on 'CanvasGradient': The value provided ('" + color + "') could not be parsed as a color.");
      let i = this._s.length;
      while (i > 0 && this._s[i - 2] > offset) i -= 2;
      this._s.splice(i, 0, offset, c.v);
    }
  }
  class CanvasPattern { constructor(img, rep) { this._k = 3; this._img = img; this._rep = rep; } setTransform() { I.logOnce('c2d:pattern-transform', 'canvas: CanvasPattern.setTransform is ignored'); } }
  class ImageData {
    constructor(a, b, c, d) {
      if (a instanceof Uint8ClampedArray) {
        const w = b >>> 0;
        if (!w || a.length % (4 * w)) throw domError('IndexSizeError', 'The input data length is not a multiple of (4 * width).');
        this.data = a; this.width = w; this.height = c === undefined ? a.length / 4 / w : c >>> 0;
      } else {
        const w = a >>> 0, h = b >>> 0;
        if (!w || !h) throw domError('IndexSizeError', 'The source width/height is 0.');
        this.width = w; this.height = h; this.data = new Uint8ClampedArray(w * h * 4);
      }
      this.colorSpace = 'srgb';
    }
  }
  class TextMetrics {}

  // ---------------------------------------------------------------- the context
  // state saved by save(): the Float64Array plus these fields
  const SAVED = ['_fill', '_stroke', '_fillObj', '_strokeObj', '_font', '_fontPx', '_align', '_baseline', '_lineCap', '_miter', '_lineJoin',
    '_direction', '_shadowColor', '_shadowBlur', '_shadowX', '_shadowY', '_filter', '_dash', '_dashOffset', '_smoothQ', '_op', '_clipRect'];
  let warnShadow = false, warnFilter = false;

  class CanvasRenderingContext2D {
    constructor(canvas, attrs) {
      this.canvas = canvas;
      this._attrs = attrs || {};
      this._S = new Float64Array(S_COUNT);
      this._stack = [];
      this._alloc();
      this._reset();
    }
    _alloc() {
      const w = this.canvas._w, h = this.canvas._h;
      this.__w = w; this.__h = h; this.__premul = true;
      this.__rgba = new ArrayBuffer(w * h * 4);
      this._surf = C.surface(this.__rgba, w, h, this._S);
    }
    _resize() { this._alloc(); this._reset(); }
    _reset() {
      const S = this._S;
      S.fill(0);
      S[S_A] = 1; S[S_D] = 1; S[S_ALPHA] = 1; S[S_SMOOTH] = 1; S[S_FILL] = 255; S[S_STROKE] = 255; S[S_LINEW] = 1;
      this._fill = '#000000'; this._stroke = '#000000'; this._fillObj = null; this._strokeObj = null;
      this._font = '10px sans-serif'; this._fontPx = 10; S[S_FONT] = parseFont('10px sans-serif').id;
      this._align = 'start'; this._baseline = 'alphabetic'; this._direction = 'ltr';
      this._lineCap = 'butt'; this._lineJoin = 'miter'; this._miter = 10;
      this._shadowColor = 'rgba(0, 0, 0, 0)'; this._shadowBlur = 0; this._shadowX = 0; this._shadowY = 0;
      this._filter = 'none'; this._dash = []; this._dashOffset = 0; this._smoothQ = 'low'; this._op = 'source-over'; this._clipRect = null;
      this._stack.length = 0;
      this._beginPath();
    }
    // ---- state
    get fillStyle() { return this._fill; }
    set fillStyle(v) {
      if (v instanceof CanvasGradient || v instanceof CanvasPattern) { this._fill = v; this._fillObj = v; return; }
      const c = parseColor(v);
      if (c) { this._fill = c.css; this._fillObj = null; this._S[S_FILL] = c.v; }
    }
    get strokeStyle() { return this._stroke; }
    set strokeStyle(v) {
      if (v instanceof CanvasGradient || v instanceof CanvasPattern) { this._stroke = v; this._strokeObj = v; return; }
      const c = parseColor(v);
      if (c) { this._stroke = c.css; this._strokeObj = null; this._S[S_STROKE] = c.v; }
    }
    get globalAlpha() { return this._S[S_ALPHA]; }
    set globalAlpha(v) { v = +v; if (v >= 0 && v <= 1) this._S[S_ALPHA] = v; }
    get globalCompositeOperation() { return this._op; }
    set globalCompositeOperation(v) {
      const i = OPI.get(String(v));
      if (i !== undefined) { this._op = OPS[i]; this._S[S_OP] = i; }
    }
    get lineWidth() { return this._S[S_LINEW]; }
    set lineWidth(v) { v = +v; if (v > 0 && isFinite(v)) this._S[S_LINEW] = v; }
    get lineJoin() { return this._lineJoin; }
    set lineJoin(v) { v = String(v); if (v in JOINS) { this._lineJoin = v; this._S[S_JOIN] = JOINS[v]; } }
    get lineCap() { return this._lineCap; }
    set lineCap(v) { v = String(v); if (v === 'butt' || v === 'round' || v === 'square') this._lineCap = v; }
    get miterLimit() { return this._miter; }
    set miterLimit(v) { v = +v; if (v > 0 && isFinite(v)) this._miter = v; }
    get font() { return this._font; }
    set font(v) {
      const f = parseFont(v);
      if (f) { this._font = f.css; this._fontPx = f.px; this._S[S_FONT] = f.id; I.fontsUse(f.families); }
    }
    get textAlign() { return this._align; }
    set textAlign(v) { v = String(v); if (/^(start|end|left|right|center)$/.test(v)) { this._align = v; this._alignS(); } }
    _alignS() {
      const rtl = this._direction === 'rtl', a = this._align;
      this._S[S_ALIGN] = a === 'center' ? 1 : (a === 'right' || (a === 'end' && !rtl) || (a === 'start' && rtl)) ? 2 : 0;
    }
    get direction() { return this._direction; }
    set direction(v) { v = String(v); if (/^(ltr|rtl|inherit)$/.test(v)) { this._direction = v === 'inherit' ? 'ltr' : v; this._alignS(); } }
    get textBaseline() { return this._baseline; }
    set textBaseline(v) { v = String(v); if (v in BASELINES) { this._baseline = v; this._S[S_BASE] = BASELINES[v]; } }
    get imageSmoothingEnabled() { return this._S[S_SMOOTH] !== 0; }
    set imageSmoothingEnabled(v) { this._S[S_SMOOTH] = v ? 1 : 0; }
    get imageSmoothingQuality() { return this._smoothQ; }
    set imageSmoothingQuality(v) { v = String(v); if (/^(low|medium|high)$/.test(v)) this._smoothQ = v; }
    get shadowColor() { return this._shadowColor; }
    set shadowColor(v) { const c = parseColor(v); if (c) { this._shadowColor = c.css; this._shadowA = c.v & 255; } }
    get shadowBlur() { return this._shadowBlur; }
    set shadowBlur(v) { v = +v; if (v >= 0 && isFinite(v)) this._shadowBlur = v; }
    get shadowOffsetX() { return this._shadowX; }
    set shadowOffsetX(v) { v = +v; if (isFinite(v)) this._shadowX = v; }
    get shadowOffsetY() { return this._shadowY; }
    set shadowOffsetY(v) { v = +v; if (isFinite(v)) this._shadowY = v; }
    get filter() { return this._filter; }
    set filter(v) { this._filter = String(v); }
    get lineDashOffset() { return this._dashOffset; }
    set lineDashOffset(v) { v = +v; if (isFinite(v)) this._dashOffset = v; }
    get fontKerning() { return 'auto'; } set fontKerning(v) {}
    get letterSpacing() { return '0px'; } set letterSpacing(v) {}
    get wordSpacing() { return '0px'; } set wordSpacing(v) {}
    get textRendering() { return 'auto'; } set textRendering(v) {}
    get fontStretch() { return 'normal'; } set fontStretch(v) {}
    get fontVariantCaps() { return 'normal'; } set fontVariantCaps(v) {}
    _effects() {
      if (!warnShadow && this._shadowA && (this._shadowBlur || this._shadowX || this._shadowY)) { warnShadow = true; I.logOnce('c2d:shadow', 'canvas: shadows are not drawn yet'); }
      if (!warnFilter && this._filter !== 'none') { warnFilter = true; I.logOnce('c2d:filter', 'canvas: filter "' + this._filter + '" is not applied'); }
    }

    save() {
      const e = { S: this._S.slice() };
      for (const k of SAVED) e[k] = this[k];
      this._stack.push(e);
    }
    restore() {
      const e = this._stack.pop();
      if (!e) return;
      this._S.set(e.S);
      for (const k of SAVED) this[k] = e[k];
    }
    reset() { this._S.fill(0); new Uint8Array(this.__rgba).fill(0); this._reset(); }
    isContextLost() { return false; }
    getContextAttributes() { return { alpha: this._attrs.alpha !== false, desynchronized: false, colorSpace: 'srgb', willReadFrequently: !!this._attrs.willReadFrequently }; }

    // ---- transforms
    setTransform(a, b, c, d, e, f) {
      if (arguments.length === 0 || (typeof a === 'object' && a !== null)) {
        const m = a || {};
        a = m.a ?? m.m11 ?? 1; b = m.b ?? m.m12 ?? 0; c = m.c ?? m.m21 ?? 0; d = m.d ?? m.m22 ?? 1; e = m.e ?? m.m41 ?? 0; f = m.f ?? m.m42 ?? 0;
      }
      const v = [+a, +b, +c, +d, +e, +f];
      if (v.every(isFinite)) this._S.set(v, 0);
    }
    resetTransform() { this._S.set([1, 0, 0, 1, 0, 0], 0); }
    transform(a, b, c, d, e, f) {
      const n = [+a, +b, +c, +d, +e, +f];
      if (!n.every(isFinite)) return;
      const S = this._S, A = S[0], B = S[1], Cc = S[2], D = S[3], E = S[4], F = S[5];
      S[0] = A * n[0] + Cc * n[1]; S[1] = B * n[0] + D * n[1];
      S[2] = A * n[2] + Cc * n[3]; S[3] = B * n[2] + D * n[3];
      S[4] = A * n[4] + Cc * n[5] + E; S[5] = B * n[4] + D * n[5] + F;
    }
    translate(x, y) { x = +x; y = +y; if (!isFinite(x) || !isFinite(y)) return; const S = this._S; S[4] += S[0] * x + S[2] * y; S[5] += S[1] * x + S[3] * y; }
    scale(x, y) { x = +x; y = +y; if (!isFinite(x) || !isFinite(y)) return; const S = this._S; S[0] *= x; S[1] *= x; S[2] *= y; S[3] *= y; }
    rotate(r) { r = +r; if (!isFinite(r)) return; const c = Math.cos(r), s = Math.sin(r); this.transform(c, s, -s, c, 0, 0); }
    getTransform() {
      const S = this._S;
      if (G.DOMMatrix) return new G.DOMMatrix([S[0], S[1], S[2], S[3], S[4], S[5]]);
      return { a: S[0], b: S[1], c: S[2], d: S[3], e: S[4], f: S[5], is2D: true, isIdentity: S[0] === 1 && S[1] === 0 && S[2] === 0 && S[3] === 1 && S[4] === 0 && S[5] === 0 };
    }

    // ---- rectangles
    fillRect(x, y, w, h) { this._effects(); C.fillRect(this._surf, x, y, w, h, this._fillObj); }
    clearRect(x, y, w, h) { C.clearRect(this._surf, x, y, w, h); }
    strokeRect(x, y, w, h) {
      x = +x; y = +y; w = +w; h = +h;
      if (![x, y, w, h].every(isFinite)) return;
      const p = new PathData();
      if (w === 0 && h === 0) return;
      if (w === 0 || h === 0) { p.moveTo(this._S, x, y); p.lineTo(this._S, x + w, y + h); } else p.rect(this._S, x, y, w, h);
      this._strokePath(p);
    }

    // ---- paths
    _beginPath() { this._path = new PathData(); }
    beginPath() { this._path = new PathData(); }
    closePath() { this._path.closePath(); }
    moveTo(x, y) { this._path.moveTo(this._S, +x, +y); }
    lineTo(x, y) { this._path.lineTo(this._S, +x, +y); }
    rect(x, y, w, h) { this._path.rect(this._S, +x, +y, +w, +h); }
    roundRect(x, y, w, h, r) { this._path.roundRect(this._S, +x, +y, +w, +h, r); }
    arc(x, y, r, a0, a1, ccw) { this._path.arc(this._S, +x, +y, +r, +a0, +a1, !!ccw); }
    ellipse(x, y, rx, ry, rot, a0, a1, ccw) { this._path.ellipse(this._S, +x, +y, +rx, +ry, +rot, +a0, +a1, !!ccw); }
    arcTo(x1, y1, x2, y2, r) { this._path.arcTo(this._S, +x1, +y1, +x2, +y2, +r); }
    quadraticCurveTo(cx, cy, x, y) { this._path.quadTo(this._S, +cx, +cy, +x, +y); }
    bezierCurveTo(c1x, c1y, c2x, c2y, x, y) { this._path.cubicTo(this._S, +c1x, +c1y, +c2x, +c2y, +x, +y); }
    _pathArg(a) { return a instanceof Path2D ? a._resolve(this._S) : this._path; }
    fill(a, b) {
      const p = this._pathArg(a), rule = a instanceof Path2D ? b : a;
      this._effects();
      const { xy, counts } = p.polygons();
      if (counts.length) C.fillPath(this._surf, xy, counts, rule === 'evenodd', this._fillObj, false);
    }
    stroke(a) { this._effects(); this._strokePath(this._pathArg(a)); }
    _strokePath(p) {
      const S = this._S, scale = Math.sqrt(Math.abs(S[0] * S[3] - S[1] * S[2])) || 0;
      const hw = S[S_LINEW] * scale / 2;
      if (!(hw > 0)) return;
      const { xy, counts } = strokePolys(p, hw, this._lineJoin, this._lineCap, this._miter, this._dash.length ? this._dash.map((d) => d * scale) : null, this._dashOffset * scale);
      if (counts.length) C.fillPath(this._surf, xy, counts, false, this._strokeObj, true);
    }
    clip(a, b) {
      const p = this._pathArg(a);
      const r = p.deviceRect();
      let box;
      if (r) box = r;
      else {
        I.logOnce('c2d:clip', 'canvas: a non-rectangular clip is approximated by its bounding box');
        box = p.bounds();
      }
      const S = this._S;
      let x0 = Math.round(box[0]), y0 = Math.round(box[1]), x1 = Math.round(box[2]), y1 = Math.round(box[3]);
      if (S[S_CLIP]) { x0 = Math.max(x0, S[S_CX0]); y0 = Math.max(y0, S[S_CY0]); x1 = Math.min(x1, S[S_CX1]); y1 = Math.min(y1, S[S_CY1]); }
      if (x1 < x0) x1 = x0;
      if (y1 < y0) y1 = y0;
      S[S_CLIP] = 1; S[S_CX0] = x0; S[S_CY0] = y0; S[S_CX1] = x1; S[S_CY1] = y1;
    }
    isPointInPath(a, b, c, d) {
      let p = this._path, x = a, y = b, rule = c;
      if (a instanceof Path2D) { p = a._resolve(this._S); x = b; y = c; rule = d; }
      const S = this._S;
      return p.contains(S[0] * x + S[2] * y + S[4], S[1] * x + S[3] * y + S[5], rule === 'evenodd');
    }
    isPointInStroke() { return false; }
    setLineDash(d) {
      const a = Array.from(d || [], Number);
      if (a.some((v) => !(v >= 0) || !isFinite(v))) return;
      this._dash = a.length % 2 ? a.concat(a) : a;
    }
    getLineDash() { return this._dash.slice(); }
    drawFocusIfNeeded() {}
    scrollPathIntoView() {}

    // ---- text
    _useFont() { const f = parseFont(this._font); if (f) I.fontsUse(f.families); }
    fillText(text, x, y, maxWidth) {
      if (G.document.fonts._unloaded) this._useFont();
      if (maxWidth !== undefined && !(+maxWidth > 0)) return;
      this._effects();
      C.text(this._surf, String(text), +x, +y, maxWidth === undefined ? -1 : +maxWidth, false, this._fillObj);
    }
    strokeText(text, x, y, maxWidth) {
      if (G.document.fonts._unloaded) this._useFont();
      if (maxWidth !== undefined && !(+maxWidth > 0)) return;
      this._effects();
      C.text(this._surf, String(text), +x, +y, maxWidth === undefined ? -1 : +maxWidth, true, this._strokeObj);
    }
    measureText(text) {
      if (G.document.fonts._unloaded) this._useFont();
      text = String(text);
      const id = this._S[S_FONT], key = id + '\u0000' + text;
      let r = measureCache.get(key);
      if (!r) {
        r = C.measure(id, text);
        if (measureCache.size > 4096) measureCache.clear();
        measureCache.set(key, r);
      }
      const [w, left, right, asc, desc, fa, fd, ea, ed] = r;
      const al = this._S[S_ALIGN], ax = al === 1 ? w / 2 : al === 2 ? w : 0;
      const b = this._S[S_BASE];   // as in c2d.c c_text: top, middle and bottom use the em box
      const dy = b === 1 ? ea : b === 2 ? fa * 0.8 : b === 3 ? (ea - ed) / 2 : b === 4 ? -fd : b === 5 ? -ed : 0;
      const m = new TextMetrics();
      m.width = w;
      m.actualBoundingBoxLeft = left + ax; m.actualBoundingBoxRight = right - ax;
      m.actualBoundingBoxAscent = asc - dy; m.actualBoundingBoxDescent = desc + dy;
      m.fontBoundingBoxAscent = fa - dy; m.fontBoundingBoxDescent = fd + dy;
      m.emHeightAscent = ea - dy; m.emHeightDescent = ed + dy;
      m.alphabeticBaseline = -dy; m.hangingBaseline = fa * 0.8 - dy; m.ideographicBaseline = -fd - dy;
      return m;
    }

    // ---- images
    drawImage(img, a, b, c, d, e, f, g, h) {
      const src = imageSource(img);
      if (!src) return;
      const n = arguments.length;
      let sx = 0, sy = 0, sw = src.w, sh = src.h, dx, dy, dw, dh;
      if (n === 3) { dx = a; dy = b; dw = sw; dh = sh; }
      else if (n === 5) { dx = a; dy = b; dw = c; dh = d; }
      else if (n === 9) { sx = a; sy = b; sw = c; sh = d; dx = e; dy = f; dw = g; dh = h; }
      else throw new TypeError("Failed to execute 'drawImage' on 'CanvasRenderingContext2D': Valid arities are: [3, 5, 9], but " + n + ' arguments provided.');
      if (!src.w || !src.h) return;
      this._effects();
      C.drawImage(this._surf, src.o, +sx, +sy, +sw, +sh, +dx, +dy, +dw, +dh);
    }
    createImageData(w, h) {
      if (w instanceof ImageData) return new ImageData(w.width, w.height);
      return new ImageData(Math.abs(w) | 0, Math.abs(h) | 0);
    }
    getImageData(x, y, w, h) {
      x = Math.floor(+x); y = Math.floor(+y); w = Math.trunc(+w); h = Math.trunc(+h);
      if (!w || !h) throw domError('IndexSizeError', "Failed to execute 'getImageData' on 'CanvasRenderingContext2D': The source " + (!w ? 'width' : 'height') + ' is 0.');
      if (w < 0) { x += w; w = -w; }
      if (h < 0) { y += h; h = -h; }
      return new ImageData(new Uint8ClampedArray(C.getImageData(this._surf, x, y, w, h)), w, h);
    }
    putImageData(img, dx, dy, rx, ry, rw, rh) {
      if (!(img instanceof ImageData) && !(img && img.data && img.width)) throw new TypeError("Failed to execute 'putImageData' on 'CanvasRenderingContext2D': parameter 1 is not of type 'ImageData'.");
      if (rx === undefined) { rx = 0; ry = 0; rw = img.width; rh = img.height; }
      C.putImageData(this._surf, img.data, img.width, img.height, +dx, +dy, +rx, +ry, +rw, +rh);
    }

    // ---- styles
    createLinearGradient(x0, y0, x1, y1) {
      const c = [+x0, +y0, +x1, +y1];
      if (!c.every(isFinite)) throw new TypeError("Failed to execute 'createLinearGradient' on 'CanvasRenderingContext2D': The provided double value is non-finite.");
      return new CanvasGradient(1, c);
    }
    createRadialGradient(x0, y0, r0, x1, y1, r1) {
      const c = [+x0, +y0, +r0, +x1, +y1, +r1];
      if (!c.every(isFinite)) throw new TypeError("Failed to execute 'createRadialGradient' on 'CanvasRenderingContext2D': The provided double value is non-finite.");
      if (c[2] < 0 || c[5] < 0) throw domError('IndexSizeError', "Failed to execute 'createRadialGradient' on 'CanvasRenderingContext2D': The radius provided is less than 0.");
      return new CanvasGradient(2, c);
    }
    createConicGradient(a, x, y) {
      I.logOnce('c2d:conic', 'canvas: conic gradients are drawn with their first colour stop');
      return new CanvasGradient(0, [+a, +x, +y]);
    }
    createPattern(img, rep) {
      const src = imageSource(img);
      if (!src) return null;
      rep = rep === null || rep === undefined || rep === '' ? 'repeat' : String(rep);
      const r = { repeat: 0, 'repeat-x': 1, 'repeat-y': 2, 'no-repeat': 3 }[rep];
      if (r === undefined) throw domError('SyntaxError', "Failed to execute 'createPattern' on 'CanvasRenderingContext2D': The provided type ('" + rep + "') is not one of 'repeat', 'no-repeat', 'repeat-x', or 'repeat-y'.");
      // canvases are copied (the pattern keeps what the canvas showed when it was made)
      let o = src.o;
      if (src.ctx) o = { __rgba: src.ctx.__rgba.slice(0), __w: src.w, __h: src.h, __premul: true };
      return new CanvasPattern(o, r);
    }
  }

  // drawImage/createPattern source -> {o: surface or element, w, h, ctx}, or null (draws nothing)
  function imageSource(img) {
    if (img === null || img === undefined || typeof img !== 'object') throw new TypeError("Failed to execute 'drawImage' on 'CanvasRenderingContext2D': The provided value is not of type '(CSSImageValue or HTMLCanvasElement or HTMLImageElement or HTMLVideoElement or ImageBitmap or OffscreenCanvas or SVGImageElement or VideoFrame)'.");
    if (img instanceof G.OffscreenCanvas) img = img._c;
    if (img instanceof G.HTMLCanvasElement) {
      if (img._kind === '2d') return { o: img._ctx._surf, w: img._w, h: img._h, ctx: img._ctx };
      if (img._kind) { I.logOnce('c2d:webgl-source', 'canvas: drawImage from a WebGL canvas draws nothing'); return null; }
      return null;   // no context yet: transparent
    }
    if (img instanceof CanvasRenderingContext2D) return { o: img._surf, w: img.canvas._w, h: img.canvas._h, ctx: img };
    if (!img.__rgba) return null;   // not loaded (yet), or a video
    return { o: img, w: img.__w, h: img.__h, ctx: null };
  }

  // ---------------------------------------------------------------- paths (device space)
  // Subpaths are arrays of device points [x0, y0, x1, y1, ...] with a closed flag. The current
  // point is kept in user space too (for arcTo).
  class PathData {
    constructor() { this.subs = []; this.cur = null; this.ux = 0; this.uy = 0; }
    _pt(S, x, y) { return [S[0] * x + S[2] * y + S[4], S[1] * x + S[3] * y + S[5]]; }
    _tol(S) { return Math.max(Math.hypot(S[0], S[1]), Math.hypot(S[2], S[3])) || 1; }
    _ensure(S, x, y) { if (!this.cur) this.moveTo(S, x, y); }
    moveTo(S, x, y) {
      if (!isFinite(x) || !isFinite(y)) return;
      const [dx, dy] = this._pt(S, x, y);
      this.cur = { p: [dx, dy], closed: false };
      this.subs.push(this.cur);
      this.ux = x; this.uy = y;
    }
    lineTo(S, x, y) {
      if (!isFinite(x) || !isFinite(y)) return;
      if (!this.cur) { this.moveTo(S, x, y); return; }
      const [dx, dy] = this._pt(S, x, y);
      this.cur.p.push(dx, dy);
      this.ux = x; this.uy = y;
    }
    closePath() {
      if (!this.cur) return;
      this.cur.closed = true;
      const p = this.cur.p;
      this.cur = { p: [p[0], p[1]], closed: false };
      this.subs.push(this.cur);
    }
    rect(S, x, y, w, h) {
      if (![x, y, w, h].every(isFinite)) return;
      this.moveTo(S, x, y); this.lineTo(S, x + w, y); this.lineTo(S, x + w, y + h); this.lineTo(S, x, y + h); this.closePath();
      this.ux = x; this.uy = y;
    }
    roundRect(S, x, y, w, h, radii) {
      if (![x, y, w, h].every(isFinite)) return;
      let r = radii === undefined ? [0] : Array.isArray(radii) ? radii : [radii];
      r = r.map((v) => (typeof v === 'object' && v ? Math.min(+v.x || 0, +v.y || 0) : +v));
      if (r.some((v) => v < 0)) throw new RangeError("Failed to execute 'roundRect' on 'CanvasRenderingContext2D': Radius value " + r.find((v) => v < 0) + ' is negative.');
      const [tl, tr, br, bl] = r.length === 1 ? [r[0], r[0], r[0], r[0]] : r.length === 2 ? [r[0], r[1], r[0], r[1]] : r.length === 3 ? [r[0], r[1], r[2], r[1]] : r;
      const f = Math.min(1, Math.abs(w) / Math.max(tl + tr, bl + br, 1e-9), Math.abs(h) / Math.max(tl + bl, tr + br, 1e-9));
      const sx = w < 0 ? -1 : 1, sy = h < 0 ? -1 : 1;
      const R = [tl * f, tr * f, br * f, bl * f];
      this.moveTo(S, x + sx * R[0], y);
      this.lineTo(S, x + w - sx * R[1], y);
      if (R[1]) this.ellipse(S, x + w - sx * R[1], y + sy * R[1], R[1], R[1], 0, -Math.PI / 2, 0, false, sx * sy < 0);
      this.lineTo(S, x + w, y + h - sy * R[2]);
      if (R[2]) this.ellipse(S, x + w - sx * R[2], y + h - sy * R[2], R[2], R[2], 0, 0, Math.PI / 2, false, sx * sy < 0);
      this.lineTo(S, x + sx * R[3], y + h);
      if (R[3]) this.ellipse(S, x + sx * R[3], y + h - sy * R[3], R[3], R[3], 0, Math.PI / 2, Math.PI, false, sx * sy < 0);
      this.lineTo(S, x, y + sy * R[0]);
      if (R[0]) this.ellipse(S, x + sx * R[0], y + sy * R[0], R[0], R[0], 0, Math.PI, Math.PI * 1.5, false, sx * sy < 0);
      this.closePath();
    }
    arc(S, x, y, r, a0, a1, ccw) {
      if (![x, y, r, a0, a1].every(isFinite)) return;
      if (r < 0) throw domError('IndexSizeError', "Failed to execute 'arc' on 'CanvasRenderingContext2D': The radius provided (" + r + ') is negative.');
      this.ellipse(S, x, y, r, r, 0, a0, a1, ccw);
    }
    ellipse(S, x, y, rx, ry, rot, a0, a1, ccw, mirror) {
      if (![x, y, rx, ry, rot, a0, a1].every(isFinite)) return;
      if (rx < 0 || ry < 0) throw domError('IndexSizeError', "Failed to execute 'ellipse' on 'CanvasRenderingContext2D': The radius provided is negative.");
      let sweep = a1 - a0;
      if (!ccw) { if (sweep >= TAU) sweep = TAU; else { sweep %= TAU; if (sweep < 0) sweep += TAU; } }
      else { if (sweep <= -TAU) sweep = -TAU; else { sweep %= TAU; if (sweep > 0) sweep -= TAU; } }
      if (mirror) sweep = -sweep;
      // Chords at most 0.1 device px inside the curve; inner vertices pushed out by half that, so
      // the polygon straddles the curve (±0.05 px) instead of sitting inside it. Ends stay exact.
      const rr = Math.max(rx, ry) * this._tol(S);
      const step = rr > 0.25 ? 2 * Math.acos(Math.max(-1, 1 - 0.1 / rr)) : TAU / 4;
      const n = Math.min(1024, Math.max(2, Math.ceil(Math.abs(sweep) / step)));
      const grow = 1 + (1 - Math.cos(Math.abs(sweep) / n / 2)) / 2;
      const cr = Math.cos(rot), sr = Math.sin(rot);
      for (let i = 0; i <= n; i++) {
        const g = i === 0 || i === n ? 1 : grow;
        const t = a0 + sweep * i / n, ex = g * rx * Math.cos(t), ey = g * ry * Math.sin(t);
        const px = x + ex * cr - ey * sr, py = y + ex * sr + ey * cr;
        if (i === 0 && !this.cur) this.moveTo(S, px, py); else this.lineTo(S, px, py);
      }
    }
    arcTo(S, x1, y1, x2, y2, r) {
      if (![x1, y1, x2, y2, r].every(isFinite)) return;
      if (r < 0) throw domError('IndexSizeError', "Failed to execute 'arcTo' on 'CanvasRenderingContext2D': The radius provided (" + r + ') is negative.');
      if (!this.cur) { this.moveTo(S, x1, y1); return; }
      const x0 = this.ux, y0 = this.uy;
      const v1x = x0 - x1, v1y = y0 - y1, v2x = x2 - x1, v2y = y2 - y1;
      const l1 = Math.hypot(v1x, v1y), l2 = Math.hypot(v2x, v2y);
      const cross = v1x * v2y - v1y * v2x;
      if (!l1 || !l2 || !r || Math.abs(cross) < 1e-9) { this.lineTo(S, x1, y1); return; }
      const ang = Math.acos(Math.max(-1, Math.min(1, (v1x * v2x + v1y * v2y) / (l1 * l2))));
      const d = r / Math.tan(ang / 2);
      const t1x = x1 + v1x / l1 * d, t1y = y1 + v1y / l1 * d, t2x = x1 + v2x / l2 * d, t2y = y1 + v2y / l2 * d;
      const bis = r / Math.sin(ang / 2), bx = v1x / l1 + v2x / l2, by = v1y / l1 + v2y / l2, bl = Math.hypot(bx, by);
      const cx = x1 + bx / bl * bis, cy = y1 + by / bl * bis;
      this.lineTo(S, t1x, t1y);
      const s0 = Math.atan2(t1y - cy, t1x - cx), s1 = Math.atan2(t2y - cy, t2x - cx);
      this.ellipse(S, cx, cy, r, r, 0, s0, s1, cross > 0);
      this.ux = t2x; this.uy = t2y;
    }
    quadTo(S, cx, cy, x, y) {
      if (![cx, cy, x, y].every(isFinite)) return;
      this._ensure(S, cx, cy);
      const x0 = this.ux, y0 = this.uy;
      this.cubicTo(S, x0 + 2 / 3 * (cx - x0), y0 + 2 / 3 * (cy - y0), x + 2 / 3 * (cx - x), y + 2 / 3 * (cy - y), x, y);
    }
    cubicTo(S, c1x, c1y, c2x, c2y, x, y) {
      if (![c1x, c1y, c2x, c2y, x, y].every(isFinite)) return;
      this._ensure(S, c1x, c1y);
      // chord error <= 3/4 * max second difference / n^2 (device px): at most 0.05 px
      const x0 = this.ux, y0 = this.uy, k = this._tol(S);
      const d2 = Math.max(Math.hypot(x0 - 2 * c1x + c2x, y0 - 2 * c1y + c2y), Math.hypot(c1x - 2 * c2x + x, c1y - 2 * c2y + y)) * k;
      const n = Math.min(256, Math.max(2, Math.ceil(Math.sqrt(0.75 * d2 / 0.05))));
      for (let i = 1; i <= n; i++) {
        const t = i / n, u = 1 - t;
        const px = u * u * u * x0 + 3 * u * u * t * c1x + 3 * u * t * t * c2x + t * t * t * x;
        const py = u * u * u * y0 + 3 * u * u * t * c1y + 3 * u * t * t * c2y + t * t * t * y;
        this.lineTo(S, px, py);
      }
      this.ux = x; this.uy = y;
    }
    polygons() {
      let n = 0;
      const subs = this.subs.filter((s) => s.p.length >= 6);
      for (const s of subs) n += s.p.length;
      const xy = new Float64Array(n), counts = new Int32Array(subs.length);
      let o = 0;
      subs.forEach((s, i) => { xy.set(s.p, o); o += s.p.length; counts[i] = s.p.length / 2; });
      return { xy, counts };
    }
    // the device rectangle if the path is exactly one axis-aligned rectangle, else null
    deviceRect() {
      const subs = this.subs.filter((s) => s.p.length > 2);
      if (subs.length !== 1) return null;
      const p = subs[0].p;
      if (p.length !== 8 && !(p.length === 10 && p[8] === p[0] && p[9] === p[1])) return null;
      const axis = (p[0] === p[2] && p[3] === p[5] && p[4] === p[6] && p[7] === p[1]) ||
        (p[1] === p[3] && p[2] === p[4] && p[5] === p[7] && p[6] === p[0]);
      if (!axis) return null;
      return [Math.min(p[0], p[4]), Math.min(p[1], p[5]), Math.max(p[0], p[4]), Math.max(p[1], p[5])];
    }
    bounds() {
      let x0 = Infinity, y0 = Infinity, x1 = -Infinity, y1 = -Infinity;
      for (const s of this.subs) for (let i = 0; i < s.p.length; i += 2) {
        x0 = Math.min(x0, s.p[i]); x1 = Math.max(x1, s.p[i]); y0 = Math.min(y0, s.p[i + 1]); y1 = Math.max(y1, s.p[i + 1]);
      }
      return x0 <= x1 ? [x0, y0, x1, y1] : [0, 0, 0, 0];
    }
    contains(x, y, evenodd) {
      let wind = 0;
      for (const s of this.subs) {
        const p = s.p, n = p.length / 2;
        if (n < 3) continue;
        for (let i = 0; i < n; i++) {
          const ax = p[2 * i], ay = p[2 * i + 1], bx = p[2 * ((i + 1) % n)], by = p[2 * ((i + 1) % n) + 1];
          if ((ay <= y) !== (by <= y)) {
            const cx = ax + (y - ay) * (bx - ax) / (by - ay);
            if (cx > x) wind += by > ay ? 1 : -1;
          }
        }
      }
      return evenodd ? (wind & 1) === 1 : wind !== 0;
    }
  }

  // Stroke outline of a path as polygons whose nonzero union is the stroke: one quad per
  // segment, plus joins and caps (all oriented the same way).
  function strokePolys(path, hw, join, cap, miter, dash, dashOff) {
    const polys = [];
    const add = (pts) => {
      let a = 0;
      for (let i = 0, n = pts.length / 2; i < n; i++) { const j = (i + 1) % n; a += pts[2 * i] * pts[2 * j + 1] - pts[2 * j] * pts[2 * i + 1]; }
      if (Math.abs(a) < 1e-12) return;
      if (a < 0) { const r = []; for (let i = pts.length - 2; i >= 0; i -= 2) r.push(pts[i], pts[i + 1]); pts = r; }
      polys.push(pts);
    };
    const circle = (x, y) => {
      const n = Math.max(8, Math.min(128, Math.ceil(hw * 2)));
      const pts = [];
      for (let i = 0; i < n; i++) { const t = TAU * i / n; pts.push(x + hw * Math.cos(t), y + hw * Math.sin(t)); }
      add(pts);
    };
    const lines = [];
    for (const s of path.subs) {
      const p = [];
      for (let i = 0; i < s.p.length; i += 2) if (!p.length || s.p[i] !== p[p.length - 2] || s.p[i + 1] !== p[p.length - 1]) p.push(s.p[i], s.p[i + 1]);
      if (s.closed && p.length > 2 && p[0] === p[p.length - 2] && p[1] === p[p.length - 1]) p.length -= 2;
      lines.push({ p, closed: s.closed && p.length >= 4, single: s.p.length >= 2 && p.length === 2 && s.p.length > 2 });
    }
    const runs = dash ? dashLines(lines, dash, dashOff) : lines;
    for (const { p, closed, single } of runs) {
      const n = p.length / 2;
      if (n === 1) {
        if (single && cap === 'round') circle(p[0], p[1]);
        else if (single && cap === 'square') add([p[0] - hw, p[1] - hw, p[0] + hw, p[1] - hw, p[0] + hw, p[1] + hw, p[0] - hw, p[1] + hw]);
        continue;
      }
      const segs = closed ? n : n - 1;
      for (let i = 0; i < segs; i++) {
        const ax = p[2 * i], ay = p[2 * i + 1], bx = p[2 * ((i + 1) % n)], by = p[2 * ((i + 1) % n) + 1];
        const l = Math.hypot(bx - ax, by - ay);
        const nx = -(by - ay) / l * hw, ny = (bx - ax) / l * hw;
        let ex0 = 0, ey0 = 0, ex1 = 0, ey1 = 0;
        if (!closed && cap === 'square') {
          const tx = (bx - ax) / l * hw, ty = (by - ay) / l * hw;
          if (i === 0) { ex0 = -tx; ey0 = -ty; }
          if (i === segs - 1) { ex1 = tx; ey1 = ty; }
        }
        add([ax + ex0 + nx, ay + ey0 + ny, bx + ex1 + nx, by + ey1 + ny, bx + ex1 - nx, by + ey1 - ny, ax + ex0 - nx, ay + ey0 - ny]);
      }
      if (!closed && cap === 'round') { circle(p[0], p[1]); circle(p[2 * n - 2], p[2 * n - 1]); }
      const first = closed ? 0 : 1, last = closed ? n : n - 1;
      for (let i = first; i < last; i++) {
        const pi = (i - 1 + n) % n, ni = (i + 1) % n;
        const vx = p[2 * i], vy = p[2 * i + 1];
        if (join === 'round') { circle(vx, vy); continue; }
        const d1x = vx - p[2 * pi], d1y = vy - p[2 * pi + 1], d2x = p[2 * ni] - vx, d2y = p[2 * ni + 1] - vy;
        const l1 = Math.hypot(d1x, d1y), l2 = Math.hypot(d2x, d2y);
        const cross = d1x * d2y - d1y * d2x;
        if (Math.abs(cross) < 1e-12 * l1 * l2) continue;
        const side = cross > 0 ? -1 : 1;   // outer side of the turn
        const n1x = -d1y / l1 * hw * side, n1y = d1x / l1 * hw * side, n2x = -d2y / l2 * hw * side, n2y = d2x / l2 * hw * side;
        const tri = [vx, vy, vx + n1x, vy + n1y, vx + n2x, vy + n2y];
        if (join === 'miter') {
          const cosT = (d1x * d2x + d1y * d2y) / (l1 * l2), half = Math.sqrt((1 + cosT) / 2);
          if (half > 1e-6 && 1 / half <= miter) {
            const mx = n1x + n2x, my = n1y + n2y, ml = Math.hypot(mx, my), len = hw / half;
            add([vx, vy, vx + n1x, vy + n1y, vx + mx / ml * len, vy + my / ml * len, vx + n2x, vy + n2y]);
            continue;
          }
        }
        add(tri);
      }
    }
    let total = 0;
    for (const q of polys) total += q.length;
    const xy = new Float64Array(total), counts = new Int32Array(polys.length);
    let o = 0;
    polys.forEach((q, i) => { xy.set(q, o); o += q.length; counts[i] = q.length / 2; });
    return { xy, counts };
  }
  function dashLines(lines, dash, off) {
    const out = [], total = dash.reduce((a, b) => a + b, 0);
    if (!(total > 0)) return lines;
    for (const { p, closed } of lines) {
      const n = p.length / 2;
      if (n < 2) continue;
      let di = 0, left = dash[0], on = true;
      let o = ((off % total) + total) % total;
      while (o > 0) { if (o >= left) { o -= left; di = (di + 1) % dash.length; left = dash[di]; on = !on; } else { left -= o; o = 0; } }
      let cur = on ? [p[0], p[1]] : null;
      const segs = closed ? n : n - 1;
      for (let i = 0; i < segs; i++) {
        let ax = p[2 * i], ay = p[2 * i + 1];
        const bx = p[2 * ((i + 1) % n)], by = p[2 * ((i + 1) % n) + 1];
        let l = Math.hypot(bx - ax, by - ay);
        while (l > 0) {
          const t = Math.min(l, left);
          const nx = ax + (bx - ax) * t / l, ny = ay + (by - ay) * t / l;
          if (on) cur.push(nx, ny);
          ax = nx; ay = ny; l -= t; left -= t;
          if (left <= 1e-9) {
            if (on) { out.push({ p: cur, closed: false }); cur = null; } else cur = [ax, ay];
            on = !on; di = (di + 1) % dash.length; left = dash[di];
          }
        }
      }
      if (on && cur && cur.length >= 4) out.push({ p: cur, closed: false });
    }
    return out;
  }

  // Path2D records its calls and replays them with the transform in effect when it is used.
  class Path2D {
    constructor(src) {
      this._ops = [];
      if (src instanceof Path2D) this._ops = src._ops.slice();
      else if (typeof src === 'string') I.logOnce('c2d:path-svg', 'canvas: Path2D from SVG path data is not supported (empty path)');
    }
    addPath(p, m) {
      if (!(p instanceof Path2D)) return;
      if (m) this._ops.push(['_xf', m]);
      this._ops.push(...p._ops);
      if (m) this._ops.push(['_xf', null]);
    }
    _resolve(S0) {
      const d = new PathData();
      let S = S0;
      for (const [op, ...a] of this._ops) {
        if (op === '_xf') {
          if (a[0]) { const m = a[0]; const n = [m.a ?? 1, m.b ?? 0, m.c ?? 0, m.d ?? 1, m.e ?? 0, m.f ?? 0]; S = [S0[0] * n[0] + S0[2] * n[1], S0[1] * n[0] + S0[3] * n[1], S0[0] * n[2] + S0[2] * n[3], S0[1] * n[2] + S0[3] * n[3], S0[0] * n[4] + S0[2] * n[5] + S0[4], S0[1] * n[4] + S0[3] * n[5] + S0[5]]; }
          else S = S0;
          continue;
        }
        if (op === 'closePath') d.closePath(); else d[op](S, ...a);
      }
      return d;
    }
  }
  const PATH_OPS = { moveTo: 'moveTo', lineTo: 'lineTo', rect: 'rect', roundRect: 'roundRect', arc: 'arc', ellipse: 'ellipse', arcTo: 'arcTo', quadraticCurveTo: 'quadTo', bezierCurveTo: 'cubicTo', closePath: 'closePath' };
  for (const [m, op] of Object.entries(PATH_OPS)) {
    Path2D.prototype[m] = function (...a) {
      const ccw = op === 'arc' ? 5 : op === 'ellipse' ? 7 : -1;
      this._ops.push([op, ...a.map((v, i) => (i === ccw ? !!v : typeof v === 'object' ? v : +v))]);
    };
  }

  G.CanvasRenderingContext2D = CanvasRenderingContext2D; G.CanvasGradient = CanvasGradient; G.CanvasPattern = CanvasPattern;
  G.ImageData = ImageData; G.TextMetrics = TextMetrics; G.Path2D = Path2D;
  I.contextFactories['2d'] = { kind: '2d', create: (canvas, attrs) => new CanvasRenderingContext2D(canvas, attrs) };

  // canvas element: pixels for WebGL (DESIGN 5.1 source protocol) and image export
  const CP = G.HTMLCanvasElement.prototype;
  Object.defineProperties(CP, {
    __rgba: { get() { return this._kind === '2d' ? this._ctx.__rgba : undefined; }, configurable: true },
    __w: { get() { return this._w; }, configurable: true },
    __h: { get() { return this._h; }, configurable: true },
    __premul: { get() { return true; }, configurable: true },
  });
  const B64 = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/';
  function base64(u8) {
    let s = '';
    for (let i = 0; i < u8.length; i += 3) {
      const a = u8[i], b = u8[i + 1], c = u8[i + 2];
      s += B64[a >> 2] + B64[((a & 3) << 4) | ((b ?? 0) >> 4)] + (b === undefined ? '=' : B64[((b & 15) << 2) | ((c ?? 0) >> 6)]) + (c === undefined ? '=' : B64[c & 63]);
    }
    return s;
  }
  function pngOf(canvas) {
    if (canvas._kind === '2d') return C.encodePNG(canvas._ctx._surf);
    if (canvas._kind) { I.logOnce('c2d:webgl-export', 'canvas: exporting a WebGL canvas gives a blank image'); }
    const w = canvas._w, h = canvas._h, S = new Float64Array(S_COUNT);
    return C.encodePNG(C.surface(new ArrayBuffer(w * h * 4), w, h, S));
  }
  CP.toDataURL = function toDataURL(type) {
    if (type && !/^image\/png$/i.test(type)) I.logOnce('c2d:toDataURL:' + type, 'canvas: toDataURL("' + type + '") gives PNG');
    if (!this._w || !this._h) return 'data:,';
    return 'data:image/png;base64,' + base64(new Uint8Array(pngOf(this)));
  };
  CP.toBlob = function toBlob(cb, type) {
    const blob = this._w && this._h ? new G.Blob([pngOf(this)], { type: 'image/png' }) : null;
    G.setTimeout(() => cb(blob), 0);
  };

  G.OffscreenCanvas = class OffscreenCanvas {
    constructor(w, h) { const c = G.document.createElement('canvas'); c.width = w; c.height = h; this._c = c; }
    get width() { return this._c.width; } set width(v) { this._c.width = v; }
    get height() { return this._c.height; } set height(v) { this._c.height = v; }
    getContext(k, a) { return this._c.getContext(k, a); }
    convertToBlob() { return new Promise((res) => this._c.toBlob(res)); }
    transferToImageBitmap() {
      const b = new G.ImageBitmap(), ctx = this._c._kind === '2d' ? this._c._ctx : null;
      b.__rgba = ctx ? ctx.__rgba.slice(0) : new ArrayBuffer(this._c._w * this._c._h * 4);
      b.__w = b.width = this._c._w; b.__h = b.height = this._c._h; b.__premul = true;
      return b;
    }
  };
})();
