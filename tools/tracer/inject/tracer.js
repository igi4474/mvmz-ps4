// API tracer for RPG Maker MV/MZ games running in headless Chromium.
// Injected with page.addInitScript() before any page script runs.
//
// What it records (aggregated in-page, pulled by the driver with __trace.dump()):
//  - every call / getter / setter on every host (Web IDL) interface prototype,
//    on the global object's own members, and static interface members;
//  - argument "signatures" (types, enum names, selected string values);
//  - which script file called (direct caller) and which non-library file started it (origin);
//  - property lookups that MISS on host objects (feature probes, e.g. webkitAudioContext);
//  - per-frame counters (GL draws, uploads, 2D ops) per game phase;
//  - locale / Intl / WebAssembly use (QuickJS has no Intl).
// Wrapping is done on prototypes rather than with a Proxy around window/document,
// because globals and DOM members live on prototypes (and on the global object
// itself for [Global] interfaces), so this catches every instance.
(() => {
  'use strict';
  const G = globalThis;
  if (G.__trace) return;
  const CFG = G.__TRACE_CFG || {};
  const O = Object, R = Reflect;
  const defProp = O.defineProperty, getDesc = O.getOwnPropertyDescriptor;
  const ownNames = O.getOwnPropertyNames, getProto = O.getPrototypeOf, setProto = O.setPrototypeOf;
  const apply = R.apply, construct = R.construct;
  const ErrorC = Error, MapC = Map, SetC = Set, WeakMapC = WeakMap, WeakSetC = WeakSet;
  const ProxyC = Proxy, StringC = String, JSONs = JSON.stringify;
  const isInt = Number.isInteger, isArr = Array.isArray;
  const perfNow = performance.now.bind(performance);
  const MAXSIG = 60, MAXFILES = 10;

  // ---------------------------------------------------------------- store
  const entries = new MapC();   // key -> {n, sigs:Map, ov, files:Map, origins:Map, phases:Set}
  let inTrace = 0;              // re-entrancy guard: our own code must not be recorded
  let phase = 'boot';
  const origin = location.origin;

  function inc(m, k, by = 1) { m.set(k, (m.get(k) || 0) + by); }
  function entry(key) {
    let e = entries.get(key);
    if (!e) { e = { n: 0, sigs: new MapC(), ov: 0, files: new MapC(), origins: new MapC(), phases: new SetC() }; entries.set(key, e); }
    return e;
  }
  const LIB_RE = /(^|\/)libs\/|pixi|effekseer|lz-string|fpsmeter|iphone-inline|localforage|vorbis|pako|howler/i;
  function shortUrl(u) {
    if (u.startsWith(origin)) u = u.slice(origin.length + 1);
    const q = u.search(/[?#]/); if (q >= 0) u = u.slice(0, q);
    try { u = decodeURIComponent(u); } catch (_) {}
    return u;
  }
  const FRAME_RE = /((?:https?|blob):[^\s()]+?):\d+:\d+/;
  function sampleStack(e) {
    const old = ErrorC.stackTraceLimit; ErrorC.stackTraceLimit = 40;
    const st = new ErrorC().stack || ''; ErrorC.stackTraceLimit = old;
    let direct = null, orig = null;
    const lines = st.split('\n');
    for (let i = 1; i < lines.length; i++) {
      const m = FRAME_RE.exec(lines[i]); if (!m) continue;
      const f = shortUrl(m[1]);
      if (direct === null) direct = f;
      if (!LIB_RE.test(f)) { orig = f; break; }
    }
    const d = direct === null ? '(no script frame)' : direct;
    if (e.files.size < MAXFILES || e.files.has(d)) inc(e.files, d);
    if (orig && orig !== d && (e.origins.size < MAXFILES || e.origins.has(orig))) inc(e.origins, orig);
  }
  function recInner(key, sig) {
    const e = entry(key); const n = ++e.n;
    e.phases.add(phase);
    let fresh = false;
    if (sig !== undefined) {
      const c = e.sigs.get(sig);
      if (c === undefined) { if (e.sigs.size < MAXSIG) { e.sigs.set(sig, 1); fresh = true; } else e.ov++; }
      else e.sigs.set(sig, c + 1);
    }
    if (n <= 3 || (n & (n - 1)) === 0 || fresh) sampleStack(e);
  }
  // Public record function (also used by the NW.js shim and the bot).
  function rec(key, sigFn, self, args) {
    if (inTrace) return;
    inTrace++;
    try { recInner(key, sigFn ? sigFn(self, args) : undefined); }
    catch (err) { try { recInner('tracer:error', StringC(err && err.message)); } catch (_) {} }
    finally { inTrace--; }
  }
  function quiet(fn) { inTrace++; try { return fn(); } finally { inTrace--; } }

  // ---------------------------------------------------------------- signatures
  function ctorName(v) {
    try {
      const p = getProto(v);
      if (p === null) return 'Object(null)';
      const c = p.constructor;
      return (c && c.name) || 'Object';
    } catch (_) { return 'Object?'; }
  }
  function t(v) {
    switch (typeof v) {
      case 'number': return isInt(v) ? 'i' : (v !== v ? 'NaN' : 'f');
      case 'string': return 's';
      case 'boolean': return 'b';
      case 'undefined': return 'u';
      case 'function': return 'fn';
      case 'bigint': return 'big';
      case 'symbol': return 'sym';
      default: if (v === null) return 'null'; return isArr(v) ? 'Array(' + v.length + ')' : ctorName(v);
    }
  }
  function types(args) { let s = ''; for (let i = 0; i < args.length; i++) s += (i ? ',' : '') + t(args[i]); return s; }
  function trunc(s, n = 80) { s = StringC(s); return s.length > n ? s.slice(0, n) + '…' : s; }
  function urlClass(u) {
    if (typeof u !== 'string') return t(u);
    if (u.startsWith('data:')) { const m = /^data:([^;,]*)/.exec(u); return 'data:' + (m ? m[1] : ''); }
    if (u.startsWith('blob:')) return 'blob:';
    let p = u; if (p.startsWith(origin)) p = p.slice(origin.length + 1);
    if (/^[a-z]+:/i.test(p)) return trunc(p.replace(/[?#].*$/, ''), 60);
    p = p.replace(/[?#].*$/, '');
    try { p = decodeURIComponent(p); } catch (_) {}
    p = p.replace(/^\.?\//, '');
    const segs = p.split('/');
    const file = segs.pop();
    const dot = file.lastIndexOf('.');
    const ext = dot > 0 ? file.slice(dot) : '(noext)';
    const dir = segs.length ? segs.slice(0, 2).join('/') + (segs.length > 2 ? '/…' : '') + '/' : '';
    return dir + '*' + ext;
  }
  function colorClass(v) {
    if (typeof v !== 'string') return t(v);
    const s = v.trim().toLowerCase();
    if (s[0] === '#') return '#hex' + (s.length - 1);
    const m = /^([a-z-]+)\(/.exec(s); if (m) return m[1] + '()';
    return 'name:' + trunc(s, 20);
  }
  const normKey = (s) => typeof s === 'string' ? trunc(s.replace(/\d+/g, '#'), 60) : t(s);

  // WebGL enum names (WebGL1 names win over WebGL2 aliases).
  const GLN = new MapC();
  for (const C of [G.WebGL2RenderingContext, G.WebGLRenderingContext]) {
    if (!C) continue;
    for (const k of ownNames(C)) { const v = C[k]; if (typeof v === 'number' && /^[A-Z0-9_]+$/.test(k)) GLN.set(v, k); }
  }
  const en = (v) => (typeof v === 'number' ? (GLN.get(v) || ('0x' + v.toString(16))) : t(v));
  // method -> indices of enum arguments
  const GL_ENUM_ARGS = {
    enable: [0], disable: [0], isEnabled: [0], blendFunc: [0, 1], blendFuncSeparate: [0, 1, 2, 3],
    blendEquation: [0], blendEquationSeparate: [0, 1], bindBuffer: [0], bufferData: [0, 2], bufferSubData: [0],
    bindTexture: [0], texParameteri: [0, 1, 2], texParameterf: [0, 1], pixelStorei: [0], drawElements: [0, 2],
    drawArrays: [0], getParameter: [0], activeTexture: [0], bindFramebuffer: [0], framebufferTexture2D: [0, 1, 2],
    checkFramebufferStatus: [0], createShader: [0], getShaderParameter: [1], getProgramParameter: [1],
    vertexAttribPointer: [2], depthFunc: [0], stencilFunc: [0], stencilOp: [0, 1, 2], cullFace: [0], frontFace: [0],
    hint: [0, 1], readPixels: [4, 5], copyTexImage2D: [0, 2], copyTexSubImage2D: [0], generateMipmap: [0],
    bindRenderbuffer: [0], renderbufferStorage: [0, 1], framebufferRenderbuffer: [0, 1, 2],
    getShaderPrecisionFormat: [0, 1], getVertexAttrib: [1], getTexParameter: [0, 1], getBufferParameter: [0, 1],
    getFramebufferAttachmentParameter: [0, 1, 2], getRenderbufferParameter: [0, 1], getError: [],
    stencilFuncSeparate: [0, 1], stencilOpSeparate: [0, 1, 2, 3], stencilMaskSeparate: [0],
    drawElementsInstancedANGLE: [0, 2], drawArraysInstancedANGLE: [0], drawElementsInstanced: [0, 2],
    drawArraysInstanced: [0], drawBuffers: [], texStorage2D: [0, 2], texImage3D: [0], invalidateFramebuffer: [0],
    blitFramebuffer: [9], renderbufferStorageMultisample: [0, 2], readBuffer: [0], vertexAttribIPointer: [2],
  };
  // pixelStorei state per context, so uploads can be classified (premultiply / flip-Y are WebGL-only).
  const glState = new WeakMapC();
  function glS(ctx) { let s = glState.get(ctx); if (!s) { s = { pm: 0, flip: 0, cs: 1, al: 4 }; glState.set(ctx, s); } return s; }
  function srcDesc(v) {
    if (v == null) return t(v);
    const n = ctorName(v);
    if (n === 'HTMLCanvasElement' || n === 'HTMLImageElement' || n === 'HTMLVideoElement' || n === 'ImageBitmap' || n === 'OffscreenCanvas') return n;
    if (n === 'ImageData') return 'ImageData';
    return n; // typed arrays
  }
  function glSig(name) {
    if (name === 'texImage2D' || name === 'texSubImage2D') {
      return (self, a) => {
        const s = glS(self);
        const st = `pm=${s.pm},flip=${s.flip},cs=${s.cs ? 1 : 0}`;
        if (name === 'texImage2D') {
          if (a.length === 6) return `6:${en(a[0])},lvl${a[1]},${en(a[2])},${en(a[3])},${en(a[4])},${srcDesc(a[5])}|${st}`;
          return `${a.length}:${en(a[0])},lvl${a[1]},${en(a[2])},w,h,b${a[5]},${en(a[6])},${en(a[7])},${srcDesc(a[8])}|${st}`;
        }
        if (a.length === 7) return `7:${en(a[0])},lvl${a[1]},x,y,${en(a[4])},${en(a[5])},${srcDesc(a[6])}|${st}`;
        return `${a.length}:${en(a[0])},lvl${a[1]},x,y,w,h,${en(a[6])},${en(a[7])},${srcDesc(a[8])}|${st}`;
      };
    }
    if (name === 'pixelStorei') return (self, a) => {
      const s = glS(self); const pn = GLN.get(a[0]);
      if (pn === 'UNPACK_PREMULTIPLY_ALPHA_WEBGL') s.pm = +a[1]; else if (pn === 'UNPACK_FLIP_Y_WEBGL') s.flip = +a[1];
      else if (pn === 'UNPACK_COLORSPACE_CONVERSION_WEBGL') s.cs = a[1] ? 1 : 0; else if (pn === 'UNPACK_ALIGNMENT') s.al = a[1];
      return `${en(a[0])}=${typeof a[1] === 'number' && GLN.has(a[1]) && a[1] > 1 ? en(a[1]) : a[1]}`;
    };
    if (name === 'getExtension' || name === 'getSupportedExtensions') return (s, a) => StringC(a[0]);
    if (name === 'getContext') return null;
    if (name === 'clear') return (s, a) => maskNames(a[0]);
    if (name === 'shaderSource') return (s, a) => { recordShader(a[1]); return 'src#' + shaderId(a[1]); };
    if (name === 'getUniformLocation' || name === 'getAttribLocation' || name === 'bindAttribLocation') return (s, a) => trunc(a[a.length - 1], 40);
    if (name === 'colorMask' || name === 'depthMask') return (s, a) => types(a);
    if (/^uniform/.test(name)) return (s, a) => types(a);
    const idx = GL_ENUM_ARGS[name];
    if (idx) return (s, a) => { let out = ''; for (let i = 0; i < a.length; i++) out += (i ? ',' : '') + (idx.includes(i) ? en(a[i]) : t(a[i])); return out; };
    return (s, a) => types(a);
  }
  function maskNames(m) {
    const n = []; if (m & 0x4000) n.push('COLOR'); if (m & 0x100) n.push('DEPTH'); if (m & 0x400) n.push('STENCIL');
    return n.join('|') || StringC(m);
  }
  const shaders = new MapC(); // source -> id
  function shaderId(src) { return shaders.has(src) ? shaders.get(src) : -1; }
  function recordShader(src) { if (typeof src === 'string' && !shaders.has(src) && shaders.size < 500) shaders.set(src, shaders.size); }

  // String values we keep verbatim (they decide what our runtime must implement).
  const VALUE_SETTERS = new SetC([
    'CanvasRenderingContext2D.font', 'CanvasRenderingContext2D.globalCompositeOperation', 'CanvasRenderingContext2D.textAlign',
    'CanvasRenderingContext2D.textBaseline', 'CanvasRenderingContext2D.lineJoin', 'CanvasRenderingContext2D.lineCap',
    'CanvasRenderingContext2D.imageSmoothingEnabled', 'CanvasRenderingContext2D.imageSmoothingQuality', 'CanvasRenderingContext2D.filter',
    'CanvasRenderingContext2D.direction', 'CanvasRenderingContext2D.fontKerning', 'CanvasRenderingContext2D.letterSpacing',
    'CanvasRenderingContext2D.textRendering', 'CanvasRenderingContext2D.fontStretch', 'CanvasRenderingContext2D.fontVariantCaps',
    'XMLHttpRequest.responseType', 'HTMLImageElement.crossOrigin', 'HTMLMediaElement.preload', 'HTMLMediaElement.crossOrigin',
    'HTMLMediaElement.loop', 'HTMLMediaElement.autoplay', 'HTMLMediaElement.muted', 'HTMLMediaElement.playsInline',
    'HTMLVideoElement.playsInline', 'Element.id', 'Element.className', 'HTMLElement.dir', 'Document.title',
    'AudioBufferSourceNode.loop', 'BiquadFilterNode.type', 'OscillatorNode.type', 'PannerNode.panningModel',
    'PannerNode.distanceModel', 'HTMLCanvasElement.width', 'HTMLCanvasElement.height', 'Document.cookie',
    'CSSStyleDeclaration.cssText', 'HTMLLinkElement.rel', 'HTMLScriptElement.type', 'HTMLScriptElement.async',
    'HTMLInputElement.type', 'HTMLElement.contentEditable', 'Element.slot', 'Window.name',
  ]);
  const COLOR_SETTERS = new SetC(['CanvasRenderingContext2D.fillStyle', 'CanvasRenderingContext2D.strokeStyle', 'CanvasRenderingContext2D.shadowColor']);
  const URL_SETTERS = new SetC(['HTMLImageElement.src', 'HTMLMediaElement.src', 'HTMLScriptElement.src', 'HTMLLinkElement.href',
    'HTMLSourceElement.src', 'HTMLAnchorElement.href', 'HTMLIFrameElement.src', 'HTMLImageElement.srcset']);
  const TEXT_SETTERS = new SetC(['Node.textContent', 'Element.innerHTML', 'HTMLElement.innerText', 'Element.outerHTML', 'Node.nodeValue']);

  function setterSig(key) {
    if (VALUE_SETTERS.has(key)) return (s, a) => (typeof a[0] === 'string' ? '"' + trunc(a[0], 60) + '"' : (typeof a[0] === 'number' && !isInt(a[0]) ? 'f' : (typeof a[0] === 'number' ? StringC(a[0]) : t(a[0]))));
    if (COLOR_SETTERS.has(key)) return (s, a) => colorClass(a[0]);
    if (URL_SETTERS.has(key)) return (s, a) => urlClass(a[0]);
    if (TEXT_SETTERS.has(key)) return (self, a) => {
      const rn = ctorName(self);
      if (rn === 'HTMLStyleElement' || /@font-face|@import/.test(StringC(a[0]))) return rn + ':' + trunc(StringC(a[0]).replace(/\s+/g, ' '), 300);
      return rn + ':' + t(a[0]);
    };
    if (key.startsWith('CSSStyleDeclaration.') || key.startsWith('CSSStyleProperties.')) return (s, a) => (typeof a[0] === 'string' ? (a[0].length > 30 ? 's' : '"' + a[0].replace(/\d+(\.\d+)?/g, '#') + '"') : t(a[0]));
    if (key.endsWith('.onload') || /\.on[a-z]+$/.test(key)) return (self, a) => ctorName(self) + ':' + t(a[0]);
    return (s, a) => t(a[0]);
  }
  // Method signatures that need more than argument types.
  function methodSig(iface, name, key) {
    if (/^(WebGL2?RenderingContext|ANGLE_|OES_|EXT_|WEBGL_)/.test(iface)) return glSig(name);
    switch (key) {
      case 'Document.createElement': case 'Document.createElementNS': return (s, a) => StringC(a[a.length - 1]).toLowerCase();
      case 'Document.getElementById': case 'Document.querySelector': case 'Document.querySelectorAll':
      case 'Element.querySelector': case 'Element.querySelectorAll': case 'Document.getElementsByTagName':
      case 'Element.getElementsByTagName': case 'Document.getElementsByClassName':
      case 'Element.setAttribute': case 'Element.getAttribute': case 'Element.removeAttribute': case 'Element.hasAttribute':
      case 'DOMTokenList.add': case 'DOMTokenList.remove': case 'DOMTokenList.toggle': case 'DOMTokenList.contains':
      case 'CSSStyleDeclaration.setProperty': case 'CSSStyleDeclaration.getPropertyValue': case 'CSSStyleDeclaration.removeProperty':
      case 'Window.matchMedia': case 'MediaQueryList.addListener':
        return (s, a) => '"' + trunc(a[0], 60) + '"' + (a.length > 1 ? ',' + types(a.slice(1)) : '');
      case 'EventTarget.addEventListener': case 'EventTarget.removeEventListener': case 'EventTarget.dispatchEvent':
        return (self, a) => {
          const rn = self === G ? 'window' : self === G.document ? 'document' : ctorName(self);
          const ty = key.endsWith('dispatchEvent') ? (a[0] && a[0].type) : a[0];
          const opt = a[2] === undefined ? '' : ',' + (typeof a[2] === 'object' && a[2] ? '{' + O.keys(a[2]).join(',') + '}' : t(a[2]));
          return rn + ':' + ty + opt;
        };
      case 'HTMLCanvasElement.getContext': case 'OffscreenCanvas.getContext':
        return (s, a) => StringC(a[0]) + (a[1] ? ' ' + JSONs(a[1]) : '');
      case 'HTMLCanvasElement.toDataURL': case 'HTMLCanvasElement.toBlob': return (s, a) => types(a) + (typeof a[0] === 'string' ? ' ' + a[0] : '');
      case 'HTMLMediaElement.canPlayType': return (s, a) => '"' + a[0] + '"';
      case 'XMLHttpRequest.open': return (s, a) => StringC(a[0]).toUpperCase() + ' ' + urlClass(a[1]) + (a.length > 2 ? ' async=' + a[2] : '');
      case 'XMLHttpRequest.setRequestHeader': case 'XMLHttpRequest.overrideMimeType': case 'XMLHttpRequest.getResponseHeader': return (s, a) => '"' + trunc(a[0], 40) + '"';
      case 'Storage.getItem': case 'Storage.setItem': case 'Storage.removeItem': return (s, a) => normKey(a[0]) + (a.length > 1 ? ' (' + StringC(a[1]).length + ' chars)' : '');
      case 'Window.fetch': return (s, a) => urlClass(typeof a[0] === 'string' ? a[0] : a[0] && a[0].url) + (a[1] ? ' {' + O.keys(a[1]).join(',') + '}' : '');
      case 'Window.setTimeout': case 'Window.setInterval': return (s, a) => t(a[0]) + ',' + (typeof a[1] !== 'number' ? t(a[1]) : a[1] === 0 ? '0' : a[1] < 20 ? '<20' : a[1] < 200 ? '<200' : '>=200') + (a.length > 2 ? ',+args' : '');
      case 'CanvasRenderingContext2D.drawImage': return (s, a) => a.length + ':' + srcDesc(a[0]);
      case 'CanvasRenderingContext2D.fillText': case 'CanvasRenderingContext2D.strokeText':
        return (s, a) => (a.length > 3 ? 'maxWidth' : 'noMax') + (typeof a[0] === 'string' && /[^\x00-\x7f]/.test(a[0]) ? ',nonASCII' : '');
      case 'CanvasRenderingContext2D.measureText': return (s, a) => (typeof a[0] === 'string' && /[^\x00-\x7f]/.test(a[0]) ? 'nonASCII' : 'ascii');
      case 'CanvasRenderingContext2D.getImageData': case 'CanvasRenderingContext2D.putImageData': case 'CanvasRenderingContext2D.createImageData':
        return (s, a) => a.length + 'args';
      case 'CanvasRenderingContext2D.createPattern': return (s, a) => srcDesc(a[0]) + ',' + a[1];
      case 'CanvasRenderingContext2D.setTransform': case 'CanvasRenderingContext2D.transform': return (s, a) => a.length + 'args';
      case 'BaseAudioContext.decodeAudioData': return (s, a) => types(a) + (a[0] && a[0].byteLength !== undefined ? ' ' + (a[0].byteLength < 65536 ? '<64K' : a[0].byteLength < 1048576 ? '<1M' : '>=1M') : '');
      case 'AudioScheduledSourceNode.start': case 'AudioBufferSourceNode.start': case 'AudioScheduledSourceNode.stop': return (s, a) => a.length + 'args';
      case 'AudioParam.setValueAtTime': case 'AudioParam.linearRampToValueAtTime': case 'AudioParam.exponentialRampToValueAtTime':
      case 'AudioParam.setTargetAtTime': case 'AudioParam.cancelScheduledValues': return (s, a) => types(a);
      case 'FontFaceSet.load': case 'FontFaceSet.check': return (s, a) => '"' + trunc(a[0], 60) + '"';
      case 'Element.requestFullscreen': case 'Document.exitFullscreen': return (s, a) => types(a);
      case 'Window.getComputedStyle': return (s, a) => ctorName(a[0]);
      case 'URL.createObjectURL': return (s, a) => ctorName(a[0]) + (a[0] && a[0].type !== undefined ? ' type="' + a[0].type + '"' : '');
      case 'Node.appendChild': case 'Node.removeChild': case 'Node.insertBefore': case 'Node.replaceChild':
        return (self, a) => (self === G.document.body ? 'body' : ctorName(self)) + '<-' + ctorName(a[0]);
    }
    return (self, a) => types(a);
  }
  function ctorSig(name) {
    switch (name) {
      case 'Image': case 'Audio': return (s, a) => types(a) + (name === 'Audio' && a[0] ? ' ' + urlClass(a[0]) : '');
      case 'FontFace': return (s, a) => '"' + trunc(a[0], 40) + '",' + (typeof a[1] === 'string' ? (a[1].startsWith('url(') ? 'url(' + urlClass(a[1].replace(/^url\(["']?|["']?\)$/g, '')) + ')' : 's') : t(a[1])) + (a[2] ? ',' + JSONs(a[2]) : '');
      case 'Blob': case 'File': return (s, a) => (isArr(a[0]) ? '[' + a[0].map(t).join(',') + ']' : t(a[0])) + (a[1] ? ' ' + JSONs(a[1]) : '');
      case 'AudioContext': case 'webkitAudioContext': case 'OfflineAudioContext': return (s, a) => a[0] && typeof a[0] === 'object' ? JSONs(a[0]) : types(a);
      case 'Worker': case 'SharedWorker': return (s, a) => urlClass(a[0]);
      case 'TextDecoder': case 'TextEncoder': return (s, a) => (a[0] ? '"' + a[0] + '"' : '') + (a[1] ? ' ' + JSONs(a[1]) : '');
      case 'Event': case 'CustomEvent': case 'KeyboardEvent': case 'MouseEvent': case 'UIEvent': case 'TouchEvent': case 'PointerEvent':
        return (s, a) => '"' + a[0] + '"';
      case 'URL': return (s, a) => urlClass(a[0]);
      case 'Request': return (s, a) => urlClass(typeof a[0] === 'string' ? a[0] : '');
    }
    return (s, a) => types(a);
  }

  // ---------------------------------------------------------------- per-frame counters
  const FRAME_KEYS = ['glCalls', 'draws', 'texUploads', 'texUploadPx', 'bufUploads', 'bufBytes', 'ctx2dCalls', 'fillText', 'drawImage2d', 'getImageData', 'shaderCompiles', 'programLinks', 'xhr', 'audioStarts'];
  const cur = O.create(null); for (const k of FRAME_KEYS) cur[k] = 0;
  const frameStats = new MapC(); // phase -> {frames, sum{}, max{}, dtSum, dtMax}
  let lastFrameT = 0, lastTs = -1;
  function closeFrame(ts) {
    if (ts === lastTs) return; // several rAF callbacks in one frame
    lastTs = ts;
    const tnow = perfNow();
    let fs = frameStats.get(phase);
    if (!fs) { fs = { frames: 0, sum: O.create(null), max: O.create(null), dtSum: 0, dtMax: 0, jsSum: 0, jsMax: 0 }; for (const k of FRAME_KEYS) { fs.sum[k] = 0; fs.max[k] = 0; } frameStats.set(phase, fs); }
    fs.frames++;
    if (lastFrameT) { const dt = tnow - lastFrameT; fs.dtSum += dt; if (dt > fs.dtMax) fs.dtMax = dt; }
    lastFrameT = tnow;
    for (const k of FRAME_KEYS) { const v = cur[k]; fs.sum[k] += v; if (v > fs.max[k]) fs.max[k] = v; cur[k] = 0; }
  }
  function pxOf(name, a) {
    if (name === 'texImage2D' && a.length === 6 || name === 'texSubImage2D' && a.length === 7) {
      const s = a[a.length - 1]; if (!s) return 0;
      const w = s.naturalWidth || s.videoWidth || s.width || 0, h = s.naturalHeight || s.videoHeight || s.height || 0; return w * h;
    }
    if (name === 'texImage2D') return (a[3] | 0) * (a[4] | 0);
    if (name === 'texSubImage2D') return (a[4] | 0) * (a[5] | 0);
    return 0;
  }
  function frameCount(iface, name, a) {
    if (/^(WebGL|ANGLE_|OES_)/.test(iface)) {
      cur.glCalls++;
      if (name.startsWith('draw')) cur.draws++;
      else if (name === 'texImage2D' || name === 'texSubImage2D') { cur.texUploads++; cur.texUploadPx += pxOf(name, a); }
      else if (name === 'bufferData' || name === 'bufferSubData') { cur.bufUploads++; const d = a[name === 'bufferData' ? 1 : 2]; cur.bufBytes += typeof d === 'number' ? d : (d && d.byteLength) || 0; }
      else if (name === 'compileShader') cur.shaderCompiles++;
      else if (name === 'linkProgram') cur.programLinks++;
    } else if (iface === 'CanvasRenderingContext2D') {
      cur.ctx2dCalls++;
      if (name === 'fillText' || name === 'strokeText') cur.fillText++;
      else if (name === 'drawImage') cur.drawImage2d++;
      else if (name === 'getImageData') cur.getImageData++;
    } else if (iface === 'XMLHttpRequest' && name === 'send') cur.xhr++;
    else if (name === 'start' && /Audio(Scheduled|BufferSource)/.test(iface)) cur.audioStarts++;
  }
  const COUNTED = /^(WebGL|ANGLE_|OES_|CanvasRenderingContext2D$|XMLHttpRequest$|AudioScheduledSourceNode$|AudioBufferSourceNode$)/;

  // ---------------------------------------------------------------- wrappers
  const origOf = new WeakMapC();
  const wrappedProtos = new WeakSetC();
  function copyNameLen(w, orig) {
    try { defProp(w, 'name', { value: orig.name, configurable: true }); } catch (_) {}
    try { defProp(w, 'length', { value: orig.length, configurable: true }); } catch (_) {}
  }
  function wrapFn(orig, key, sigFn, iface, name) {
    const counted = iface && COUNTED.test(iface);
    const w = function (...args) {
      if (!inTrace) { rec(key, sigFn, this, args); if (counted) frameCount(iface, name, args); }
      return new.target ? construct(orig, args, new.target) : apply(orig, this, args);
    };
    copyNameLen(w, orig); origOf.set(w, orig);
    return w;
  }
  function wrapGet(orig, key) {
    const w = function () { if (!inTrace) rec(key + ' [get]'); return apply(orig, this, []); };
    copyNameLen(w, orig); origOf.set(w, orig); return w;
  }
  function wrapSet(orig, key, sigFn) {
    const w = function (v) { if (!inTrace) rec(key + ' [set]', sigFn, this, [v]); return apply(orig, this, [v]); };
    copyNameLen(w, orig); origOf.set(w, orig); return w;
  }
  function wrapMembers(obj, prefix, iface, skip) {
    for (const name of ownNames(obj)) {
      if (name === 'constructor' || (skip && skip.has(name))) continue;
      let d; try { d = getDesc(obj, name); } catch (_) { continue; }
      if (!d || !d.configurable) continue;
      const key = prefix + '.' + name;
      try {
        if (typeof d.value === 'function') {
          if (/^[A-Z]/.test(name) && getDesc(d.value, 'prototype')) continue; // nested constructor
          d.value = wrapFn(d.value, key, methodSig(iface, name, key), iface, name);
          defProp(obj, name, d);
        } else if (d.get || d.set) {
          if (d.get) d.get = wrapGet(d.get, key);
          if (d.set) d.set = wrapSet(d.set, key, setterSig(key));
          defProp(obj, name, d);
        }
      } catch (_) {}
    }
  }
  function wrapProto(iface, proto) {
    if (!proto || wrappedProtos.has(proto)) return;
    wrappedProtos.add(proto);
    wrapMembers(proto, iface, iface);
  }
  // Make Function.prototype.toString hide our wrappers (some code checks for "[native code]").
  {
    const fts = Function.prototype.toString;
    const w = function () { const o = origOf.get(this); return apply(fts, o || this, []); };
    origOf.set(w, fts); copyNameLen(w, fts);
    defProp(Function.prototype, 'toString', { value: w, writable: true, configurable: true });
  }

  // ---------------------------------------------------------------- interfaces + globals
  const ES = new SetC(('Object Function Array Number parseFloat parseInt Infinity NaN undefined Boolean String Symbol Date Promise RegExp ' +
    'Error AggregateError EvalError RangeError ReferenceError SyntaxError TypeError URIError globalThis JSON Math Intl ArrayBuffer ' +
    'Atomics Uint8Array Int8Array Uint16Array Int16Array Uint32Array Int32Array Float32Array Float64Array Float16Array Uint8ClampedArray ' +
    'BigUint64Array BigInt64Array DataView Map BigInt Set WeakMap WeakSet Proxy Reflect FinalizationRegistry WeakRef decodeURI ' +
    'decodeURIComponent encodeURI encodeURIComponent escape unescape eval isFinite isNaN console SharedArrayBuffer WebAssembly ' +
    'Iterator AsyncDisposableStack DisposableStack SuppressedError Temporal').split(' '));
  const SKIP_GLOBALS = new SetC(['__TRACE_CFG', '__trace', 'window', 'self', 'document', 'location', 'top', 'frames', 'parent',
    'globalThis', 'chrome', 'external', 'onmessage', 'customElements']);
  const isIface = (n, v) => typeof v === 'function' && /^[A-Z]/.test(n) && !!getDesc(v, 'prototype');
  // Image/Audio/Option are legacy factory functions sharing HTMLImageElement.prototype etc.:
  // their prototype must be named after the real interface.
  const isRealIface = (n, v) => { try { return v.prototype && getDesc(v.prototype, 'constructor') && v.prototype.constructor === v; } catch (_) { return false; } };

  const globalNames = ownNames(G);
  const ifaces = [];
  for (const n of globalNames) {
    if (ES.has(n) || SKIP_GLOBALS.has(n)) continue;
    let d; try { d = getDesc(G, n); } catch (_) { continue; }
    if (d && 'value' in d && isIface(n, d.value)) ifaces.push([n, d.value]);
  }
  // 1. interface prototypes
  for (const [n, C] of ifaces) { try { if (isRealIface(n, C)) wrapProto(n, C.prototype); } catch (_) {} }
  // 2. static members of interfaces (URL.createObjectURL, ...)
  for (const [n, C] of ifaces) { try { wrapMembers(C, n, n, new SetC(['prototype', 'length', 'name', 'arguments', 'caller'])); } catch (_) {} }
  // 3. global object own members ([Global] interface: Window methods/attributes live on the instance)
  const ctorProxies = new MapC();
  function ctorProxy(n, C) {
    if (ctorProxies.has(C)) return ctorProxies.get(C);
    const sig = ctorSig(n);
    const p = new ProxyC(C, {
      construct(tgt, args, nt) { if (!inTrace) rec('new ' + n, sig, null, args); return construct(tgt, args, nt === p ? tgt : nt); },
      apply(tgt, self, args) { if (!inTrace) rec(n + '() [call without new]', null); return apply(tgt, self, args); },
    });
    ctorProxies.set(C, p); origOf.set(p, C);
    return p;
  }
  for (const n of globalNames) {
    if (ES.has(n) || SKIP_GLOBALS.has(n)) continue;
    let d; try { d = getDesc(G, n); } catch (_) { continue; }
    if (!d || !d.configurable) continue;
    const key = 'Window.' + n;
    try {
      if ('value' in d && isIface(n, d.value)) {
        let cur = ctorProxy(n, d.value);
        defProp(G, n, { configurable: true, enumerable: d.enumerable,
          get() { if (!inTrace) rec('global ' + n + ' [get]'); return cur; },
          set(v) { if (!inTrace) rec('global ' + n + ' [set]', (s, a) => t(a[0]), null, [v]); cur = v; } });
      } else if (typeof d.value === 'function') {
        d.value = wrapFn(d.value, key, methodSig('Window', n, key), 'Window', n); defProp(G, n, d);
      } else if (d.get || d.set) {
        if (d.get) d.get = wrapGet(d.get, key);
        if (d.set) d.set = wrapSet(d.set, key, setterSig(key));
        defProp(G, n, d);
      }
    } catch (_) {}
  }
  // `new Image()` creates an HTMLImageElement; record both the constructor and what it is.
  // 4. JS-engine features our runtime (QuickJS) may lack or implement differently.
  function wrapNamespace(nsName) {
    const ns = G[nsName]; if (!ns) return;
    for (const n of ownNames(ns)) {
      const d = getDesc(ns, n); if (!d || !d.configurable || typeof d.value !== 'function') continue;
      const C = d.value, key = nsName + '.' + n;
      const p = new ProxyC(C, {
        construct(tgt, args, nt) { if (!inTrace) rec('new ' + key, (s, a) => types(a) + (typeof a[0] === 'string' ? ' "' + a[0] + '"' : '') + (a[1] && typeof a[1] === 'object' ? ' ' + O.keys(a[1]).join(',') : ''), null, args); return construct(tgt, args, nt === p ? tgt : nt); },
        apply(tgt, self, args) { if (!inTrace) rec(key + '()', (s, a) => types(a), null, args); return apply(tgt, self, args); },
      });
      origOf.set(p, C);
      try { defProp(ns, n, { ...d, value: p }); } catch (_) {}
    }
    // record the namespace read itself
    const gd = getDesc(G, nsName);
    if (gd && gd.configurable) {
      let v = ns;
      defProp(G, nsName, { configurable: true, enumerable: gd.enumerable, get() { if (!inTrace) rec('global ' + nsName + ' [get]'); return v; }, set(x) { v = x; } });
    }
  }
  wrapNamespace('Intl');
  wrapNamespace('WebAssembly');
  for (const n of ['SharedArrayBuffer', 'Atomics']) {
    const gd = getDesc(G, n); if (!gd || !gd.configurable) continue; let v = gd.value;
    defProp(G, n, { configurable: true, enumerable: gd.enumerable, get() { if (!inTrace) rec('global ' + n + ' [get]'); return v; }, set(x) { v = x; } });
  }
  const LOCALE = [[String.prototype, 'String', ['localeCompare', 'normalize', 'toLocaleUpperCase', 'toLocaleLowerCase']],
    [Number.prototype, 'Number', ['toLocaleString']], [Date.prototype, 'Date', ['toLocaleString', 'toLocaleDateString', 'toLocaleTimeString']],
    [Array.prototype, 'Array', ['toLocaleString']], [BigInt.prototype, 'BigInt', ['toLocaleString']]];
  for (const [proto, pn, names] of LOCALE) {
    for (const n of names) {
      const d = getDesc(proto, n); if (!d) continue;
      d.value = wrapFn(d.value, 'js:' + pn + '.prototype.' + n, (s, a) => types(a) + (typeof a[0] === 'string' && n !== 'localeCompare' ? ' "' + a[0] + '"' : '') + (n === 'localeCompare' && a.length > 1 ? ' +locale/options' : ''));
      defProp(proto, n, d);
    }
  }

  // 5. WebGL extension objects have no global interface: wrap them on first sight.
  function wrapExtension(ext) {
    if (!ext || typeof ext !== 'object') return ext;
    const proto = getProto(ext);
    if (proto && !wrappedProtos.has(proto)) { const n = ctorName(ext); quiet(() => wrapProto(n, proto)); }
    return ext;
  }
  for (const C of [G.WebGLRenderingContext, G.WebGL2RenderingContext]) {
    if (!C) continue;
    const d = getDesc(C.prototype, 'getExtension'); if (!d) continue;
    const inner = d.value;
    d.value = function (...a) { return wrapExtension(apply(inner, this, a)); };
    copyNameLen(d.value, inner); origOf.set(d.value, origOf.get(inner) || inner);
    defProp(C.prototype, 'getExtension', d);
  }

  // 6. Lookups of properties that do not exist on host objects (feature probes).
  //    A single Proxy is put at the end of each root prototype chain (before Object.prototype).
  // Chrome makes the global object's prototype chain (Window.prototype, WindowProperties,
  // EventTarget.prototype) immutable, so for EventTarget subclasses a second Proxy (target
  // EventTarget.prototype) goes between EventTarget.prototype and each direct child
  // (Node, XMLHttpRequestEventTarget, AudioNode, ...). Probes on `window` itself can't be caught
  // at runtime; the static scanner lists those.
  const missHandler = {
    get(tg, k, r) {
      if (!inTrace && typeof k === 'string' && !(k in tg)) {
        rec('missing ' + k, (s, a) => (a[0] === G ? 'window' : a[0] === G.document ? 'document' : ctorName(a[0])), null, [r]);
      }
      return R.get(tg, k, r);
    },
    has(tg, k) {
      const h = R.has(tg, k);
      if (!h && !inTrace && typeof k === 'string') rec('missing ' + k, () => '(in / typeof / global identifier)');
      return h;
    },
  };
  const missProxy = new ProxyC(O.prototype, missHandler);
  const ETP = G.EventTarget && G.EventTarget.prototype;
  const missProxyET = ETP ? new ProxyC(ETP, missHandler) : null;
  // Interfaces with named/indexed getters (CSSStyleDeclaration, Storage, collections) must keep
  // a plain prototype chain: with a Proxy in it, V8 treats every named property as shadowed, so
  // e.g. `div.style.fontFamily = x` becomes a JS expando and MV's GameFont never loads.
  const NAMED = new SetC(['CSSStyleDeclaration', 'CSSStyleProperties', 'Storage', 'DOMStringMap']);
  const hasNamed = (n, p) => NAMED.has(n) || !!getDesc(p, 'item') || !!getDesc(p, 'namedItem');
  const roots = [];
  for (const [n, C] of ifaces) {
    const p = C.prototype;
    try {
      if (!p || !isRealIface(n, C) || ES.has(n) || hasNamed(n, p)) continue;
      const pp = getProto(p);
      if (pp === O.prototype) roots.push([n, p, missProxy]);
      else if (ETP && pp === ETP) roots.push([n, p, missProxyET]);
    } catch (_) {}
  }
  let missInstalled = 0, missFailed = [];
  for (const [n, p, px] of roots) { try { setProto(p, px); missInstalled++; } catch (_) { missFailed.push(n); } }

  // ---------------------------------------------------------------- frames
  // requestAnimationFrame was wrapped above as Window.requestAnimationFrame; frame accounting
  // needs the callback, so wrap once more around the wrapped function.
  {
    const raf = G.requestAnimationFrame;
    const w = function (cb) {
      return apply(raf, this, [typeof cb === 'function' ? function (ts) { if (!inTrace) closeFrame(ts); return apply(cb, this, [ts]); } : cb]);
    };
    copyNameLen(w, raf); origOf.set(w, origOf.get(raf) || raf);
    defProp(G, 'requestAnimationFrame', { value: w, writable: true, configurable: true, enumerable: true });
  }

  // ---------------------------------------------------------------- errors seen by the page
  const pageErrors = [];
  inTrace++;
  G.addEventListener('error', (ev) => { quiet(() => { if (pageErrors.length < 200) pageErrors.push({ phase, msg: StringC(ev.message), src: ev.filename ? shortUrl(ev.filename) + ':' + ev.lineno : '' }); }); }, true);
  // MV/MZ catch exceptions themselves (SceneManager.catchException -> console.error + error screen),
  // so window 'error' never fires for them: record console.error with an Error/stack argument too.
  {
    const ce = console.error;
    console.error = function (...a) {
      quiet(() => {
        // MV passes e.stack (a string), MZ the Error object
        const e = a.find((x) => (x && typeof x === 'object' && (x.stack || x.message)) || (typeof x === 'string' && /\n\s+at /.test(x)));
        if (e && pageErrors.length < 200) pageErrors.push({ phase, msg: 'console.error: ' + StringC(typeof e === 'string' ? e : (e.stack || e.message)).slice(0, 600) });
      });
      return apply(ce, this, a);
    };
  }
  G.addEventListener('unhandledrejection', (ev) => { quiet(() => { if (pageErrors.length < 200) pageErrors.push({ phase, msg: 'unhandledrejection: ' + StringC(ev.reason && (ev.reason.stack || ev.reason.message) || ev.reason) }); }); });
  inTrace--;

  // ---------------------------------------------------------------- export
  const objOf = (m) => { const o = {}; for (const [k, v] of m) o[k] = v; return o; };
  defProp(G, '__trace', {
    enumerable: false, configurable: false, writable: false,
    value: O.freeze({
      rec, quiet, urlClass, types, ctorName, trunc,
      setPhase(p) { phase = StringC(p); },
      get phase() { return phase; },
      dump() {
        return quiet(() => {
          const out = {};
          for (const [k, e] of entries) out[k] = { n: e.n, sigs: objOf(e.sigs), sigOverflow: e.ov, files: objOf(e.files), origins: objOf(e.origins), phases: [...e.phases] };
          const frames = {};
          for (const [p, fs] of frameStats) frames[p] = fs;
          return { entries: out, frames, shaders: [...shaders.keys()], pageErrors: pageErrors.slice(), info: { ifaces: ifaces.length, missRoots: missInstalled, missFailed, wrapped: true, globalNames: globalNames.slice(), ua: navigator.userAgent } };
        });
      },
    }),
  });
})();
