// Headless spike: just enough of a browser for MV/MZ to boot and play with nothing drawn.
// Event loop (timers, resource loads, animation frames), a small DOM, XHR/fetch/Image/Blob,
// a no-op Canvas 2D, fake Web Audio, storage, fonts. The null WebGL context is in nullgl.js.
// This is spike code: the real runtime implements these natively (docs/DESIGN.md).
(() => {
  'use strict';
  const G = globalThis;
  const H = G.__host;
  const BASE = 'http://game.local/';
  const stats = G.__stats = { c2d: 0, gl: 0, draws: 0, uploadPx: 0, xhr: 0, images: 0, scripts: 0 };

  // ---------------------------------------------------------------- event loop
  let seq = 0;
  const timers = new Map();          // id -> {due, fn, args, interval}
  let ioQueue = [];                  // resource completions: run in order, all in the current frame
  let rafList = [];
  const loop = G.__loop = {
    onAfterFrame: null,
    start() { bootDocument(); return 0; },
    // One task: an I/O completion, else the earliest due timer. Returns 1 if one ran.
    runTask(now) {
      if (ioQueue.length) { const t = ioQueue.shift(); safeCall(t); return 1; }
      let best = null;
      for (const t of timers.values()) if (t.due <= now && (!best || t.due < best.due || (t.due === best.due && t.id < best.id))) best = t;
      if (!best) return 0;
      if (best.interval != null) best.due = Math.max(best.due + best.interval, now + 1); else timers.delete(best.id);
      safeCall(() => best.fn.apply(G, best.args));
      return 1;
    },
    runFrame(now) {
      const list = rafList; rafList = [];
      for (const r of list) if (!r.cancelled) safeCall(() => r.fn(now));
      return 0;
    },
    afterFrame(frame) { return loop.onAfterFrame ? loop.onAfterFrame(frame) : 0; },
  };
  const queueIo = (fn) => { ioQueue.push(fn); };
  function reportError(e) {
    H.log('[uncaught] ' + (e && e.stack ? e.message + '\n' + e.stack : String(e)));
    try { dispatch(G, { type: 'error', error: e, message: e && e.message }); } catch (_) {}
  }
  function safeCall(fn) { try { fn(); } catch (e) { reportError(e); } }

  G.setTimeout = (fn, delay, ...args) => {
    if (typeof fn !== 'function') return 0;
    const id = ++seq; timers.set(id, { id, due: H.now() + Math.max(1, +delay || 0), fn, args, interval: null }); return id;
  };
  G.setInterval = (fn, delay, ...args) => {
    const id = ++seq, iv = Math.max(1, +delay || 0); timers.set(id, { id, due: H.now() + iv, fn, args, interval: iv }); return id;
  };
  G.clearTimeout = G.clearInterval = (id) => { timers.delete(id); };
  G.setImmediate = (fn, ...args) => G.setTimeout(fn, 0, ...args);
  G.queueMicrotask = (fn) => { Promise.resolve().then(fn); };
  G.requestAnimationFrame = (fn) => { const r = { id: ++seq, fn, cancelled: false }; rafList.push(r); return r.id; };
  G.cancelAnimationFrame = (id) => { for (const r of rafList) if (r.id === id) r.cancelled = true; };
  G.performance = { now: () => H.now(), timeOrigin: 0, mark() {}, measure() {}, getEntriesByName: () => [] };

  // ---------------------------------------------------------------- events
  class Event {
    constructor(type, init) { this.type = type; this.target = null; this.currentTarget = null; this.defaultPrevented = false; Object.assign(this, init || {}); }
    preventDefault() { this.defaultPrevented = true; }
    stopPropagation() {} stopImmediatePropagation() {}
  }
  G.Event = Event; G.CustomEvent = class extends Event { constructor(t, i) { super(t, i); this.detail = i && i.detail; } };
  G.KeyboardEvent = class extends Event {}; G.MouseEvent = class extends Event {}; G.TouchEvent = class extends Event {};
  class EventTarget {
    addEventListener(type, fn, opts) {
      if (!fn) return;
      const L = this.__l || (this.__l = Object.create(null));
      (L[type] || (L[type] = [])).includes(fn) || L[type].push(fn);
    }
    removeEventListener(type, fn) { const a = this.__l && this.__l[type]; if (a) { const i = a.indexOf(fn); if (i >= 0) a.splice(i, 1); } }
    dispatchEvent(ev) { dispatch(this, ev); return !ev.defaultPrevented; }
  }
  G.EventTarget = EventTarget;
  function dispatch(target, ev) {
    if (!(ev instanceof Event)) { const e = new Event(ev.type); Object.assign(e, ev); ev = e; }
    if (!ev.target) ev.target = target;
    ev.currentTarget = target;
    const h = target['on' + ev.type];
    if (typeof h === 'function') safeCall(() => h.call(target, ev));
    const a = target.__l && target.__l[ev.type];
    if (a) for (const fn of a.slice()) safeCall(() => (typeof fn === 'function' ? fn.call(target, ev) : fn.handleEvent(ev)));
  }
  G.__dispatch = dispatch;
  // window = globalThis, with EventTarget methods
  for (const k of ['addEventListener', 'removeEventListener', 'dispatchEvent']) G[k] = EventTarget.prototype[k];

  // ---------------------------------------------------------------- DOM
  const byTag = { CANVAS: null, IMG: null, VIDEO: null, AUDIO: null, SCRIPT: null };
  class Node extends EventTarget {
    constructor(tag) {
      super();
      this.tagName = this.nodeName = tag.toUpperCase();
      this.nodeType = 1; this.childNodes = []; this.parentNode = null; this.style = {};
      this.id = ''; this.className = ''; this._attrs = Object.create(null); this._html = '';
      this.classList = { add() {}, remove() {}, contains: () => false, toggle() {} };
      this.dataset = {};
    }
    get children() { return this.childNodes; }
    get firstChild() { return this.childNodes[0] || null; }
    get lastChild() { return this.childNodes[this.childNodes.length - 1] || null; }
    get parentElement() { return this.parentNode; }
    appendChild(c) { return this.insertBefore(c, null); }
    insertBefore(c, ref) {
      if (c.parentNode) c.parentNode.removeChild(c);
      const i = ref ? this.childNodes.indexOf(ref) : -1;
      if (i >= 0) this.childNodes.splice(i, 0, c); else this.childNodes.push(c);
      c.parentNode = this;
      if (isConnected(this)) connect(c);
      return c;
    }
    removeChild(c) { const i = this.childNodes.indexOf(c); if (i >= 0) this.childNodes.splice(i, 1); c.parentNode = null; return c; }
    remove() { if (this.parentNode) this.parentNode.removeChild(this); }
    setAttribute(k, v) { this._attrs[k] = String(v); if (k === 'id') this.id = String(v); }
    getAttribute(k) { return k in this._attrs ? this._attrs[k] : null; }
    removeAttribute(k) { delete this._attrs[k]; }
    hasAttribute(k) { return k in this._attrs; }
    getElementsByTagName(tag) {
      const out = [], T = tag.toUpperCase();
      const walk = (n) => { for (const c of n.childNodes) { if (T === '*' || c.tagName === T) out.push(c); walk(c); } };
      walk(this); out.item = (i) => out[i] || null; return out;
    }
    querySelector(sel) { return null; }
    querySelectorAll(sel) { return []; }
    getBoundingClientRect() { const w = this.width || G.innerWidth, h = this.height || G.innerHeight; return { left: 0, top: 0, x: 0, y: 0, width: w, height: h, right: w, bottom: h }; }
    get offsetLeft() { return 0; } get offsetTop() { return 0; }
    get offsetWidth() { return this.width || 0; } get offsetHeight() { return this.height || 0; }
    get clientWidth() { return this.width || 0; } get clientHeight() { return this.height || 0; }
    get innerHTML() { return this._html; } set innerHTML(v) { this._html = String(v); this.childNodes.length = 0; }
    get textContent() { return this._html; } set textContent(v) { this._html = String(v); this.childNodes.length = 0; }
    get innerText() { return this._html; } set innerText(v) { this._html = String(v); }
    get outerHTML() { const t = this.tagName.toLowerCase(); return '<' + t + (this.id ? ' id="' + this.id + '"' : '') + '>' + this._html + '</' + t + '>'; }
    focus() {} blur() {} click() {}
    webkitRequestFullScreen() {} requestFullscreen() { return Promise.resolve(); }
    cloneNode() { return document.createElement(this.tagName); }
    contains(n) { for (; n; n = n.parentNode) if (n === this) return true; return false; }
  }
  const isConnected = (n) => { for (; n; n = n.parentNode) if (n.nodeType === 9) return true; return false; };
  function connect(n) {
    if (n.tagName === 'SCRIPT') loadScriptElement(n);
    for (const c of n.childNodes.slice()) connect(c);
  }
  G.Node = Node; G.Element = Node; G.HTMLElement = Node;
  class HTMLDivElement extends Node { constructor() { super('div'); } } G.HTMLDivElement = HTMLDivElement;

  class HTMLCanvasElement extends Node {
    constructor() { super('canvas'); this._w = 300; this._h = 150; this._ctx = null; this._kind = null; }
    get width() { return this._w; } set width(v) { this._w = v >>> 0; }
    get height() { return this._h; } set height(v) { this._h = v >>> 0; }
    getContext(kind, attrs) {
      if (kind === '2d') {
        if (this._kind && this._kind !== '2d') return null;
        this._kind = '2d'; return this._ctx || (this._ctx = new CanvasRenderingContext2D(this));
      }
      if (kind === 'webgl' || kind === 'experimental-webgl') {
        if (this._kind && this._kind !== 'webgl') return null;
        this._kind = 'webgl'; return this._ctx || (this._ctx = new G.WebGLRenderingContext(this, attrs || {}));
      }
      return null;   // webgl2: WebGL 1 only (docs/DESIGN.md)
    }
    toDataURL() { return 'data:image/png;base64,'; }
    toBlob(cb) { G.setTimeout(() => cb(new Blob([]))); }
  }
  G.HTMLCanvasElement = HTMLCanvasElement;

  // ---------------------------------------------------------------- Canvas 2D (no-op, counted)
  const fontSize = new Map();
  const sizeOf = (font) => {
    let s = fontSize.get(font);
    if (s === undefined) { const m = /(\d+(?:\.\d+)?)px/.exec(font); s = m ? +m[1] : 10; fontSize.set(font, s); }
    return s;
  };
  class CanvasGradient { addColorStop() { stats.c2d++; } }
  G.CanvasGradient = CanvasGradient;
  class CanvasRenderingContext2D {
    constructor(canvas) {
      this.canvas = canvas; this.fillStyle = '#000000'; this.strokeStyle = '#000000'; this.font = '10px sans-serif';
      this.globalAlpha = 1; this.globalCompositeOperation = 'source-over'; this.lineWidth = 1; this.textAlign = 'start';
      this.textBaseline = 'alphabetic'; this.imageSmoothingEnabled = true; this.shadowColor = 'rgba(0,0,0,0)';
      this.shadowBlur = 0; this.shadowOffsetX = 0; this.shadowOffsetY = 0; this.lineJoin = 'miter'; this.lineCap = 'butt';
      this.miterLimit = 10; this.filter = 'none'; this._stack = [];
    }
    measureText(text) {
      stats.c2d++;
      const s = sizeOf(this.font); let w = 0;
      for (let i = 0; i < text.length; i++) w += text.charCodeAt(i) > 0x2e80 ? s : s * 0.55;
      return { width: w, actualBoundingBoxAscent: s * 0.8, actualBoundingBoxDescent: s * 0.2, fontBoundingBoxAscent: s * 0.9, fontBoundingBoxDescent: s * 0.25 };
    }
    getImageData(x, y, w, h) { stats.c2d++; return new ImageData(w, h); }
    createImageData(w, h) { stats.c2d++; return typeof w === 'object' ? new ImageData(w.width, w.height) : new ImageData(w, h); }
    putImageData() { stats.c2d++; }
    createLinearGradient() { stats.c2d++; return new CanvasGradient(); }
    createRadialGradient() { stats.c2d++; return new CanvasGradient(); }
    createPattern() { stats.c2d++; return {}; }
    save() { stats.c2d++; this._stack.push([this.fillStyle, this.strokeStyle, this.font, this.globalAlpha, this.globalCompositeOperation, this.lineWidth, this.textAlign, this.textBaseline]); }
    restore() {
      stats.c2d++; const s = this._stack.pop();
      if (s) [this.fillStyle, this.strokeStyle, this.font, this.globalAlpha, this.globalCompositeOperation, this.lineWidth, this.textAlign, this.textBaseline] = s;
    }
    isPointInPath() { return false; }
    getTransform() { return { a: 1, b: 0, c: 0, d: 1, e: 0, f: 0 }; }
    getLineDash() { return []; }
  }
  for (const m of ['fillRect', 'clearRect', 'strokeRect', 'drawImage', 'fillText', 'strokeText', 'beginPath', 'closePath',
    'moveTo', 'lineTo', 'arc', 'arcTo', 'rect', 'ellipse', 'quadraticCurveTo', 'bezierCurveTo', 'fill', 'stroke', 'clip',
    'setTransform', 'resetTransform', 'transform', 'translate', 'scale', 'rotate', 'setLineDash', 'roundRect']) {
    CanvasRenderingContext2D.prototype[m] = function () { stats.c2d++; };
  }
  G.CanvasRenderingContext2D = CanvasRenderingContext2D;
  class ImageData { constructor(w, h) { this.width = w; this.height = h; this.data = new Uint8ClampedArray(w * h * 4); } }
  G.ImageData = ImageData;

  // ---------------------------------------------------------------- URLs, Blob, files
  const blobs = new Map(); let blobSeq = 0;
  class Blob {
    constructor(parts, opts) {
      const chunks = (parts || []).map((p) => typeof p === 'string' ? new TextEncoder().encode(p)
        : p instanceof ArrayBuffer ? new Uint8Array(p) : p instanceof Blob ? p._bytes : new Uint8Array(p.buffer, p.byteOffset, p.byteLength));
      const n = chunks.reduce((a, c) => a + c.length, 0), b = new Uint8Array(n); let o = 0;
      for (const c of chunks) { b.set(c, o); o += c.length; }
      this._bytes = b; this.size = n; this.type = (opts && opts.type) || '';
    }
    arrayBuffer() { return Promise.resolve(this._bytes.slice().buffer); }
    text() { return Promise.resolve(new TextDecoder().decode(this._bytes)); }
  }
  G.Blob = Blob;
  class URLc {
    constructor(u, base) { this.href = resolveUrl(u, base); }
    toString() { return this.href; }
    static createObjectURL(b) { const u = 'blob:' + BASE + (++blobSeq); blobs.set(u, b._bytes); return u; }
    static revokeObjectURL(u) { blobs.delete(u); }
  }
  G.URL = URLc; G.webkitURL = URLc;
  function resolveUrl(u, base) {
    u = String(u);
    if (/^[a-z]+:/i.test(u)) return u;
    const b = base || BASE;
    return b.slice(0, b.lastIndexOf('/') + 1) + u.replace(/^\.\//, '');
  }
  // URL -> path relative to the game folder, or null for non-file URLs
  function toPath(u) {
    u = resolveUrl(u);
    if (!u.startsWith(BASE)) return null;
    let p = u.slice(BASE.length).replace(/[?#].*$/, '');
    try { p = decodeURIComponent(p); } catch (_) {}
    return p;
  }
  const readUrl = (u, mode) => {
    if (String(u).startsWith('blob:')) { const b = blobs.get(String(u)); return b ? (mode === 'text' ? new TextDecoder().decode(b) : b.slice().buffer) : null; }
    const p = toPath(u); return p == null ? null : H.read(p, mode);
  };

  if (typeof G.TextDecoder === 'undefined') {
    G.TextDecoder = class { constructor(enc) { this.encoding = 'utf-8'; }
      decode(buf) {
        if (!buf) return '';
        const b = buf instanceof ArrayBuffer ? new Uint8Array(buf) : new Uint8Array(buf.buffer, buf.byteOffset, buf.byteLength);
        let s = '', i = 0; const parts = [];
        while (i < b.length) {
          let c = b[i++];
          if (c >= 0xf0) c = ((c & 7) << 18) | ((b[i++] & 63) << 12) | ((b[i++] & 63) << 6) | (b[i++] & 63);
          else if (c >= 0xe0) c = ((c & 15) << 12) | ((b[i++] & 63) << 6) | (b[i++] & 63);
          else if (c >= 0xc0) c = ((c & 31) << 6) | (b[i++] & 63);
          s += String.fromCodePoint(c);
          if (s.length > 8192) { parts.push(s); s = ''; }
        }
        parts.push(s); return parts.join('');
      } };
  }
  if (typeof G.TextEncoder === 'undefined') {
    G.TextEncoder = class { encode(s) {
      const out = []; for (const ch of String(s)) { const c = ch.codePointAt(0);
        if (c < 0x80) out.push(c); else if (c < 0x800) out.push(0xc0 | c >> 6, 0x80 | c & 63);
        else if (c < 0x10000) out.push(0xe0 | c >> 12, 0x80 | c >> 6 & 63, 0x80 | c & 63);
        else out.push(0xf0 | c >> 18, 0x80 | c >> 12 & 63, 0x80 | c >> 6 & 63, 0x80 | c & 63); }
      return new Uint8Array(out); } };
  }
  G.atob = G.atob || ((s) => { const t = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/'; let o = '', b = 0, n = 0;
    for (const ch of String(s).replace(/[^A-Za-z0-9+/]/g, '')) { b = (b << 6) | t.indexOf(ch); n += 6; if (n >= 8) { n -= 8; o += String.fromCharCode((b >> n) & 255); } } return o; });
  G.btoa = G.btoa || ((s) => { const t = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/'; let o = '';
    for (let i = 0; i < s.length; i += 3) { const a = s.charCodeAt(i), b = s.charCodeAt(i + 1), c = s.charCodeAt(i + 2);
      o += t[a >> 2] + t[((a & 3) << 4) | (b >> 4 || 0)] + (i + 1 < s.length ? t[((b & 15) << 2) | (c >> 6 || 0)] : '=') + (i + 2 < s.length ? t[c & 63] : '='); } return o; });

  // ---------------------------------------------------------------- XHR + fetch
  class XMLHttpRequest extends EventTarget {
    constructor() { super(); this.readyState = 0; this.status = 0; this.response = null; this.responseText = ''; this.responseType = ''; this._mime = null; }
    open(method, url, async) { this._url = String(url); this._async = async !== false; this.readyState = 1; }
    overrideMimeType(m) { this._mime = m; }
    setRequestHeader() {}
    getResponseHeader() { return null; }
    getAllResponseHeaders() { return ''; }
    abort() { this._aborted = true; }
    send() {
      stats.xhr++;
      const done = () => {
        if (this._aborted) return;
        const bin = this.responseType === 'arraybuffer' || this.responseType === 'blob';
        const data = readUrl(this._url, bin ? 'bin' : 'text');
        this.readyState = 4;
        if (data == null) { this.status = 404; this.response = null; this.responseText = ''; }
        else {
          this.status = 200;
          if (this.responseType === 'blob') this.response = new Blob([data]);
          else if (bin) this.response = data;
          else if (this.responseType === 'json') { try { this.response = JSON.parse(data); } catch (_) { this.response = null; } }
          else { this.response = this.responseText = data; }
        }
        dispatch(this, new Event('readystatechange'));
        dispatch(this, new Event('load'));
        dispatch(this, new Event('loadend'));
      };
      if (this._async) queueIo(done); else done();
    }
  }
  G.XMLHttpRequest = XMLHttpRequest;
  class Response {
    constructor(buf, url) { this._buf = buf; this.url = url; this.ok = buf != null; this.status = buf != null ? 200 : 404; this.headers = { get: () => null }; }
    arrayBuffer() { return Promise.resolve(this._buf); }
    text() { return Promise.resolve(new TextDecoder().decode(this._buf)); }
    json() { return this.text().then(JSON.parse); }
    blob() { return Promise.resolve(new Blob([this._buf])); }
    get body() {
      let sent = false; const buf = this._buf;
      return { getReader: () => ({ read: () => new Promise((res) => queueIo(() => {
        if (sent) res({ done: true, value: undefined }); else { sent = true; res({ done: false, value: new Uint8Array(buf) }); } })),
        cancel() { return Promise.resolve(); }, releaseLock() {} }) };
    }
  }
  G.Response = Response;
  G.fetch = (url) => new Promise((res, rej) => { stats.xhr++; queueIo(() => {
    const u = typeof url === 'object' ? url.url || url.href : url;
    const b = readUrl(u, 'bin'); res(new Response(b, u)); }); });

  // ---------------------------------------------------------------- images
  function imageSize(bytes) {
    const b = new Uint8Array(bytes);
    if (b.length >= 24 && b[0] === 0x89 && b[1] === 0x50) {
      const dv = new DataView(bytes); return [dv.getUint32(16), dv.getUint32(20)];
    }
    if (b[0] === 0xff && b[1] === 0xd8) {
      let i = 2;
      while (i + 9 < b.length) {
        if (b[i] !== 0xff) return null;
        const m = b[i + 1], len = (b[i + 2] << 8) | b[i + 3];
        if (m >= 0xc0 && m <= 0xcf && m !== 0xc4 && m !== 0xc8 && m !== 0xcc) return [(b[i + 7] << 8) | b[i + 8], (b[i + 5] << 8) | b[i + 6]];
        i += 2 + len;
      }
    }
    return null;
  }
  class HTMLImageElement extends Node {
    constructor(w, h) { super('img'); this._src = ''; this.width = w || 0; this.height = h || 0; this.naturalWidth = 0; this.naturalHeight = 0; this.complete = false; this.crossOrigin = null; }
    get src() { return this._src; }
    set src(v) {
      this._src = v = String(v); this.complete = false;
      if (!v) return;
      stats.images++;
      queueIo(() => {
        if (this._src !== v) return;
        let head = null;
        if (v.startsWith('blob:')) { const b = blobs.get(v); head = b ? b.slice(0, 65536).buffer : null; }
        else if (v.startsWith('data:')) head = null;
        else { const p = toPath(v); head = p == null ? null : H.read(p, 32); }
        let size = head ? imageSize(head) : null;
        if (!size && head && !v.startsWith('blob:')) { const p = toPath(v); const full = H.read(p, 65536); size = full && imageSize(full); }
        if (size && H.decodeImage) {
          // render mode: real pixels for texImage2D (src/webgl reads __rgba/__w/__h)
          const img = H.decodeImage(readUrl(v, 'bin'));
          if (img) { this.__rgba = img.rgba; this.__w = img.width; this.__h = img.height; size = [img.width, img.height]; }
          else size = null;
        }
        if (!size) { this.complete = true; dispatch(this, new Event('error')); return; }
        this.width = this.naturalWidth = size[0]; this.height = this.naturalHeight = size[1]; this.complete = true;
        dispatch(this, new Event('load'));
      });
    }
    decode() { return new Promise((res, rej) => { if (this.complete) res(); else { this.addEventListener('load', () => res()); this.addEventListener('error', () => rej(new Error('decode'))); } }); }
  }
  G.HTMLImageElement = HTMLImageElement; G.Image = HTMLImageElement;

  // ---------------------------------------------------------------- media (video stub: loaded, then ended)
  class HTMLMediaElement extends Node {
    constructor(tag) { super(tag); this._src = ''; this.volume = 1; this.muted = false; this.paused = true; this.currentTime = 0; this.duration = 0; this.loop = false; this.autoplay = false; this.videoWidth = 0; this.videoHeight = 0; this.readyState = 0; }
    canPlayType(t) { return /ogg/.test(t) ? 'probably' : /webm/.test(t) && this.tagName === 'VIDEO' ? 'maybe' : ''; }
    get src() { return this._src; }
    set src(v) { this._src = String(v); if (this.tagName === 'VIDEO' && v) queueIo(() => { this.readyState = 4; dispatch(this, new Event('loadeddata')); dispatch(this, new Event('canplay')); }); }
    load() {}
    play() { this.paused = false; if (this.tagName === 'VIDEO') G.setTimeout(() => { this.paused = true; dispatch(this, new Event('ended')); }, 50); return Promise.resolve(); }
    pause() { this.paused = true; }
  }
  G.HTMLMediaElement = HTMLMediaElement;
  G.HTMLVideoElement = class extends HTMLMediaElement { constructor() { super('video'); } };
  G.HTMLAudioElement = class extends HTMLMediaElement { constructor() { super('audio'); } };
  G.Audio = G.HTMLAudioElement;

  // ---------------------------------------------------------------- scripts
  let pendingScripts = 0, loadFired = false;
  const allScripts = [];
  const SUBST = { 'effekseer.min.js': 'stubs/effekseer.js', 'vorbisdecoder.js': 'stubs/vorbisdecoder.js' };
  class HTMLScriptElement extends Node {
    constructor() { super('script'); this._src = ''; this.type = ''; this.async = true; this.defer = false; }
    get src() { return this._src ? resolveUrl(this._src) : ''; }
    set src(v) { this._src = String(v); }
  }
  G.HTMLScriptElement = HTMLScriptElement;
  function runScript(el, path) {
    const base = path.split('/').pop();
    const sub = SUBST[base];
    const prev = document.currentScript; document.currentScript = el;
    stats.scripts++;
    const ok = sub ? (H.log('substituted ' + path + ' -> spike ' + sub), H.evalFile(sub, true)) : H.evalFile(path, false);
    document.currentScript = prev;
    return ok;
  }
  function loadScriptElement(el) {
    if (el._loaded || !el._src) return;
    el._loaded = true; allScripts.push(el); pendingScripts++;
    queueIo(() => {
      const p = toPath(el.src);
      const ok = p != null && runScript(el, p);
      pendingScripts--;
      dispatch(el, new Event(ok ? 'load' : 'error'));
      maybeFireLoad();
    });
  }
  function maybeFireLoad() {
    if (loadFired || pendingScripts > 0 || !document._parsed) return;
    loadFired = true;
    queueIo(() => {
      document.readyState = 'complete';
      dispatch(document, new Event('DOMContentLoaded'));
      dispatch(G, new Event('load'));
    });
  }
  // index.html: run its <script src> tags in order, like the parser, then the load event once no
  // script is pending (scripts inserted meanwhile, e.g. plugins, delay it as in a browser).
  function bootDocument() {
    const html = H.read('index.html', 'text');
    if (!html) throw new Error('index.html not found');
    const re = /<script\b[^>]*\bsrc\s*=\s*["']([^"']+)["'][^>]*>/gi;
    let m;
    while ((m = re.exec(html))) {
      const el = new HTMLScriptElement(); el._src = m[1]; el._loaded = true;
      document.body.childNodes.push(el); el.parentNode = document.body; allScripts.push(el);
      runScript(el, toPath(el.src));
    }
    document._parsed = true; document.readyState = 'interactive';
    maybeFireLoad();
  }

  // ---------------------------------------------------------------- document
  const TAGS = { canvas: HTMLCanvasElement, img: HTMLImageElement, script: HTMLScriptElement, video: G.HTMLVideoElement, audio: G.HTMLAudioElement, div: HTMLDivElement };
  class Document extends Node {
    constructor() {
      super('#document'); this.nodeType = 9;
      this.documentElement = new Node('html'); this.head = new Node('head'); this.body = new Node('body');
      this.documentElement.appendChild(this.head); this.documentElement.appendChild(this.body);
      this.childNodes.push(this.documentElement); this.documentElement.parentNode = this;
      this.currentScript = null; this.readyState = 'loading'; this.title = ''; this.visibilityState = 'visible'; this.hidden = false;
      this.webkitFullscreenElement = null; this.fullscreenElement = null; this.fullscreenEnabled = false;
      this.fonts = { status: 'loaded', check: () => true, add() {}, delete() {}, load: () => Promise.resolve([]), forEach() {} };
      this.fonts.ready = Promise.resolve(this.fonts);   // resolves to the FontFaceSet (MV keeps it and calls check())
      this.cookie = '';
    }
    createElement(tag) { const C = TAGS[String(tag).toLowerCase()]; return C ? new C(String(tag).toLowerCase()) : new Node(String(tag)); }
    createElementNS(ns, tag) { return this.createElement(tag); }
    createTextNode(t) { const n = new Node('#text'); n.nodeType = 3; n._html = String(t); return n; }
    createDocumentFragment() { return new Node('#fragment'); }
    getElementById(id) {
      const find = (n) => { for (const c of n.childNodes) { if (c.id === id) return c; const r = find(c); if (r) return r; } return null; };
      return find(this);
    }
    hasFocus() { return true; }
    webkitCancelFullScreen() {} exitFullscreen() { return Promise.resolve(); }
    execCommand() { return false; }
    get styleSheets() { return []; }
  }
  const document = new Document();
  G.document = document; G.Document = Document;
  // style elements: MV's Graphics.loadFont inserts an @font-face rule
  TAGS.style = class extends Node { constructor() { super('style'); this.sheet = { cssRules: [], insertRule(r) { this.cssRules.push(r); return 0; } }; } };

  // ---------------------------------------------------------------- window, navigator, screen
  G.window = G; G.self = G; G.top = G; G.parent = G; G.frames = G;
  G.innerWidth = 1920; G.innerHeight = 1080; G.outerWidth = 1920; G.outerHeight = 1080; G.devicePixelRatio = 1;
  G.screenX = 0; G.screenY = 0; G.pageXOffset = 0; G.pageYOffset = 0;
  G.screen = { width: 1920, height: 1080, availWidth: 1920, availHeight: 1080, orientation: { type: 'landscape-primary', angle: 0 } };
  G.location = { href: BASE + 'index.html', protocol: 'http:', host: 'game.local', hostname: 'game.local', pathname: '/index.html', search: '', hash: '', origin: 'http://game.local', reload() { H.log('location.reload() ignored'); } };
  G.history = { pushState() {}, replaceState() {}, state: null };
  G.navigator = {
    userAgent: 'Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36',
    platform: 'Win32', language: 'en-US', languages: ['en-US', 'en'], maxTouchPoints: 0, onLine: true, hardwareConcurrency: 1,
    getGamepads: () => [null, null, null, null], vendor: 'Google Inc.', appVersion: '5.0', cookieEnabled: false,
  };
  G.getComputedStyle = (el) => el.style || {};
  G.matchMedia = () => ({ matches: false, addListener() {}, removeListener() {}, addEventListener() {}, removeEventListener() {} });
  G.moveBy = G.moveTo = G.resizeBy = G.resizeTo = G.scrollTo = G.scroll = G.focus = G.blur = G.print = () => {};
  G.open = () => null; G.close = () => {};
  G.alert = (m) => H.log('alert: ' + m); G.confirm = () => false; G.prompt = () => null;
  G.isSecureContext = true;
  G.onerror = null;

  // ---------------------------------------------------------------- storage
  const mkStorage = () => {
    const m = new Map();
    return { getItem: (k) => (m.has(String(k)) ? m.get(String(k)) : null), setItem: (k, v) => { m.set(String(k), String(v)); },
      removeItem: (k) => { m.delete(String(k)); }, clear: () => m.clear(), key: (i) => [...m.keys()][i] ?? null, get length() { return m.size; } };
  };
  G.localStorage = mkStorage(); G.sessionStorage = mkStorage();
  // MZ's SceneManager.checkBrowser() demands a truthy window.indexedDB, but localforage only picks
  // its IndexedDB driver if IDBKeyRange exists too. With no IDBKeyRange it uses localStorage, so no
  // IndexedDB implementation is needed (docs/NOTES.md, Phase 1).
  G.indexedDB = { open() { throw new Error('IndexedDB is not available'); } };

  // ---------------------------------------------------------------- fonts
  G.FontFace = class { constructor(family, src) { this.family = family; this.status = 'unloaded'; }
    load() { this.status = 'loaded'; return Promise.resolve(this); } };

  // ---------------------------------------------------------------- Web Audio (fake: no sound, plausible objects)
  class AudioParam { constructor(v) { this.value = v; this.defaultValue = v; }
    setValueAtTime(v) { this.value = v; return this; } linearRampToValueAtTime(v) { this.value = v; return this; }
    exponentialRampToValueAtTime(v) { this.value = v; return this; } setTargetAtTime(v) { this.value = v; return this; }
    cancelScheduledValues() { return this; } cancelAndHoldAtTime() { return this; } }
  class AudioNode extends EventTarget { constructor(ctx) { super(); this.context = ctx; } connect(n) { return n; } disconnect() {} }
  class AudioBuffer { constructor(o) { this.numberOfChannels = o.numberOfChannels || 2; this.length = o.length; this.sampleRate = o.sampleRate; this.duration = o.length / o.sampleRate; this._ch = []; }
    getChannelData(i) { return this._ch[i] || (this._ch[i] = new Float32Array(Math.min(this.length, 1024))); }
    copyToChannel() {} copyFromChannel() {} }
  class AudioBufferSourceNode extends AudioNode {
    constructor(ctx) { super(ctx); this.buffer = null; this.loop = false; this.loopStart = 0; this.loopEnd = 0; this.playbackRate = new AudioParam(1); this.onended = null; }
    start(when, offset) { if (!this.loop && this.buffer) this._t = G.setTimeout(() => dispatch(this, new Event('ended')), (this.buffer.duration - (offset || 0)) * 1000); }
    stop() { if (this._t) G.clearTimeout(this._t); this._t = 0; }
  }
  class AudioContext extends EventTarget {
    constructor() { super(); this.sampleRate = 48000; this.state = 'running'; this.destination = new AudioNode(this); this.listener = { setPosition() {}, setOrientation() {} }; }
    get currentTime() { return H.now() / 1000; }
    createGain() { const n = new AudioNode(this); n.gain = new AudioParam(1); return n; }
    createPanner() { const n = new AudioNode(this); n.setPosition = () => {}; n.panningModel = 'equalpower'; n.positionX = new AudioParam(0); n.positionY = new AudioParam(0); n.positionZ = new AudioParam(0); return n; }
    createStereoPanner() { const n = new AudioNode(this); n.pan = new AudioParam(0); return n; }
    createBufferSource() { return new AudioBufferSourceNode(this); }
    createBuffer(ch, len, rate) { return new AudioBuffer({ numberOfChannels: ch, length: len, sampleRate: rate }); }
    createDynamicsCompressor() { return new AudioNode(this); }
    // Duration from the Ogg stream's last granule position (the real runtime decodes with libvorbis).
    decodeAudioData(buf, ok, err) {
      return new Promise((res, rej) => queueIo(() => {
        const b = new Uint8Array(buf); let gp = 0, rate = 44100;
        for (let i = b.length - 27; i >= 0; i--) if (b[i] === 0x4f && b[i + 1] === 0x67 && b[i + 2] === 0x67 && b[i + 3] === 0x53) { const dv = new DataView(buf, i + 6, 8); gp = dv.getUint32(0, true) + dv.getUint32(4, true) * 4294967296; break; }
        for (let i = 0; i + 16 < Math.min(b.length, 4096); i++) if (b[i] === 1 && b[i + 1] === 0x76 && b[i + 2] === 0x6f && b[i + 3] === 0x72) { rate = new DataView(buf, i + 12, 4).getUint32(0, true); break; }
        if (!gp) { if (err) err(new Error('decode')); rej(new Error('decode')); return; }
        const ab = new AudioBuffer({ numberOfChannels: 2, length: gp, sampleRate: rate });
        if (ok) safeCall(() => ok(ab)); res(ab);
      }));
    }
    resume() { this.state = 'running'; return Promise.resolve(); }
    suspend() { return Promise.resolve(); }
    close() { return Promise.resolve(); }
  }
  G.AudioContext = AudioContext; G.webkitAudioContext = AudioContext; G.AudioBuffer = AudioBuffer;

  // Workers are not supported (vorbisdecoder.js is substituted)
  G.Worker = undefined;
})();
