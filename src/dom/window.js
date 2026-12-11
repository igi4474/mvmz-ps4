// Prelude 7/11: window properties, navigator, screen, location, history, storage, fonts, crypto.
(() => {
  'use strict';
  const I = globalThis.__mvmzI, G = I.G, H = I.H;

  const SW = 1920, SH = 1080;   // the screen the canvas is scaled to (PS4 output)
  G.window = G; G.self = G; G.top = G; G.parent = G; G.frames = G; G.globalThis = G;
  G.frameElement = null; G.opener = null; G.closed = false; G.name = ''; G.status = '';
  G.innerWidth = SW; G.innerHeight = SH; G.outerWidth = SW; G.outerHeight = SH; G.devicePixelRatio = 1;
  G.screenX = G.screenLeft = 0; G.screenY = G.screenTop = 0;
  G.scrollX = G.pageXOffset = 0; G.scrollY = G.pageYOffset = 0;
  G.screen = { width: SW, height: SH, availWidth: SW, availHeight: SH, availLeft: 0, availTop: 0, colorDepth: 24, pixelDepth: 24,
    orientation: { type: 'landscape-primary', angle: 0, addEventListener() {}, removeEventListener() {}, lock: () => Promise.reject(new Error('not supported')), unlock() {} } };
  G.visualViewport = { width: SW, height: SH, scale: 1, offsetLeft: 0, offsetTop: 0, pageLeft: 0, pageTop: 0, addEventListener() {}, removeEventListener() {} };

  const href = I.BASE + 'index.html';
  const loc = new G.URL(href);
  G.location = {
    href, protocol: loc.protocol, host: '', hostname: '', port: '', pathname: loc.pathname, search: '', hash: '', origin: 'file://',
    ancestorOrigins: [],
    reload() { I.log('location.reload(): restarting the game is not supported yet; ignored'); },
    assign(u) { I.log('location.assign(' + u + ') ignored'); }, replace(u) { I.log('location.replace(' + u + ') ignored'); },
    toString() { return this.href; },
  };
  G.history = { length: 1, state: null, scrollRestoration: 'auto', pushState(s) { this.state = s; }, replaceState(s) { this.state = s; }, back() {}, forward() {}, go() {} };

  G.navigator = {
    userAgent: 'Mozilla/5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36',
    appVersion: '5.0 (Windows NT 10.0; Win64; x64) AppleWebKit/537.36 (KHTML, like Gecko) Chrome/120.0.0.0 Safari/537.36',
    appName: 'Netscape', appCodeName: 'Mozilla', product: 'Gecko', productSub: '20030107', vendor: 'Google Inc.', vendorSub: '',
    platform: 'Win32', language: 'en-US', languages: ['en-US', 'en'], maxTouchPoints: 0, onLine: true, hardwareConcurrency: 1,
    deviceMemory: 4, cookieEnabled: false, doNotTrack: null, pdfViewerEnabled: false, webdriver: false,
    plugins: [], mimeTypes: [],
    getGamepads: () => I.getGamepads(),
    vibrate: () => false,
    sendBeacon: () => false,
    clipboard: { writeText: () => Promise.resolve(), readText: () => Promise.resolve('') },
    userActivation: { hasBeenActive: true, isActive: true },
  };
  G.clientInformation = G.navigator;

  G.getComputedStyle = function getComputedStyle(el) {
    const s = new G.CSSStyleDeclaration();
    if (el && el.style) Object.assign(s, el.style);
    return s;
  };
  G.matchMedia = function matchMedia(q) {
    return { matches: false, media: String(q), onchange: null, addListener() {}, removeListener() {}, addEventListener() {}, removeEventListener() {}, dispatchEvent() { return true; } };
  };
  G.moveBy = G.moveTo = G.resizeBy = G.resizeTo = G.scrollTo = G.scrollBy = G.scroll = G.focus = G.blur = G.print = G.stop = function () {};
  G.open = function open(u) { I.log('window.open(' + u + ') ignored'); return null; };
  G.close = function close() { I.log('window.close(): quitting'); I.quit(0); };
  G.alert = function alert(m) { I.log('alert: ' + m); };
  G.confirm = function confirm(m) { I.log('confirm: ' + m + ' -> false'); return false; };
  G.prompt = function prompt(m) { I.log('prompt: ' + m + ' -> null'); return null; };
  G.getSelection = function getSelection() { return { removeAllRanges() {}, addRange() {}, toString: () => '', rangeCount: 0 }; };
  G.isSecureContext = true; G.crossOriginIsolated = false; G.origin = 'file://';
  G.onerror = null; G.onload = null; G.onunload = null; G.onbeforeunload = null; G.onresize = null; G.onfocus = null; G.onblur = null;
  G.onkeydown = null; G.onkeyup = null; G.onmousedown = null; G.onmouseup = null; G.onmousemove = null; G.onwheel = null;
  G.structuredClone = function structuredClone(v) {
    const seen = new Map();
    const clone = (x) => {
      if (x === null || typeof x !== 'object') { if (typeof x === 'function' || typeof x === 'symbol') throw new Error('could not be cloned'); return x; }
      if (seen.has(x)) return seen.get(x);
      let r;
      if (x instanceof Date) r = new Date(x.getTime());
      else if (x instanceof RegExp) r = new RegExp(x.source, x.flags);
      else if (x instanceof ArrayBuffer) r = x.slice(0);
      else if (ArrayBuffer.isView(x)) r = new x.constructor(x);
      else if (x instanceof Map) { r = new Map(); seen.set(x, r); for (const [k, v2] of x) r.set(clone(k), clone(v2)); return r; }
      else if (x instanceof Set) { r = new Set(); seen.set(x, r); for (const v2 of x) r.add(clone(v2)); return r; }
      else { r = Array.isArray(x) ? [] : {}; seen.set(x, r); for (const k of Object.keys(x)) r[k] = clone(x[k]); return r; }
      seen.set(x, r);
      return r;
    };
    return clone(v);
  };

  // ---------------------------------------------------------------- crypto (games: random ids)
  G.crypto = {
    getRandomValues(a) {
      const u8 = new Uint8Array(a.buffer, a.byteOffset, a.byteLength);
      for (let i = 0; i < u8.length; i++) u8[i] = (Math.random() * 256) | 0;
      return a;
    },
    randomUUID() {
      const b = G.crypto.getRandomValues(new Uint8Array(16));
      b[6] = (b[6] & 15) | 64; b[8] = (b[8] & 63) | 128;
      const h = Array.from(b, (x) => x.toString(16).padStart(2, '0')).join('');
      return h.slice(0, 8) + '-' + h.slice(8, 12) + '-' + h.slice(12, 16) + '-' + h.slice(16, 20) + '-' + h.slice(20);
    },
  };

  // ---------------------------------------------------------------- storage
  // localStorage lives in a JSON file (MvmzRuntimeConfig.storage_file), written a second after
  // the last change and when the game quits. MV/MZ save games through files under NW.js, not
  // here; plugins keep settings here.
  class Storage {
    constructor(persist) {
      // configurable: the Proxy below may leave them out of ownKeys
      Object.defineProperty(this, '_m', { value: new Map(), configurable: true });
      Object.defineProperty(this, '_persist', { value: persist, configurable: true });
      Object.defineProperty(this, '_timer', { value: 0, writable: true, configurable: true });
    }
    get length() { return this._m.size; }
    key(i) { return [...this._m.keys()][i] ?? null; }
    getItem(k) { k = String(k); return this._m.has(k) ? this._m.get(k) : null; }
    setItem(k, v) { this._m.set(String(k), String(v)); this._changed(); }
    removeItem(k) { if (this._m.delete(String(k))) this._changed(); }
    clear() { this._m.clear(); this._changed(); }
    _changed() {
      if (!this._persist || this._timer) return;
      this._timer = H.setTimer(() => { this._timer = 0; this._flush(); }, 1000, false);
    }
    _flush() { if (this._persist) H.storageSave(JSON.stringify(Object.fromEntries(this._m))); }
  }
  const storageProxy = (s) => new Proxy(s, {
    get(t, k) { if (typeof k === 'symbol' || k in t) { const v = Reflect.get(t, k, t); return typeof v === 'function' ? v.bind(t) : v; } return t.getItem(k) ?? undefined; },
    set(t, k, v) { if (typeof k === 'symbol' || k in t) return Reflect.set(t, k, v); t.setItem(k, v); return true; },
    has(t, k) { return k in t || (typeof k === 'string' && t._m.has(k)); },
    deleteProperty(t, k) { if (typeof k === 'string') t.removeItem(k); return true; },
    ownKeys(t) { return [...t._m.keys()]; },
    getOwnPropertyDescriptor(t, k) { return typeof k === 'string' && t._m.has(k) ? { value: t._m.get(k), writable: true, enumerable: true, configurable: true } : undefined; },
  });
  const local = new Storage(true);
  try {
    const saved = H.storageLoad();
    if (saved) for (const [k, v] of Object.entries(JSON.parse(saved))) local._m.set(k, String(v));
  } catch (e) { I.log('storage: saved localStorage unreadable, starting empty: ' + e); }
  G.Storage = Storage;
  G.localStorage = storageProxy(local);
  G.sessionStorage = storageProxy(new Storage(false));
  I.flushStorage = () => { if (local._timer) { H.clearTimer(local._timer); local._timer = 0; local._flush(); } };
  // MZ's SceneManager.checkBrowser() demands a truthy window.indexedDB, but localforage only
  // picks its IndexedDB driver if IDBKeyRange exists too. Without IDBKeyRange it uses
  // localStorage, so no IndexedDB implementation is needed (docs/NOTES.md, Phase 1).
  G.indexedDB = { open() { throw new Error('IndexedDB is not available'); }, deleteDatabase() { throw new Error('IndexedDB is not available'); } };

  // ---------------------------------------------------------------- fonts
  // Faces are read and handed to FreeType (host.c2d.addFont) when they load. Local files load
  // synchronously; the promises still settle asynchronously, as in a browser.
  const C2D = H.c2d;
  const GENERIC = /^(serif|sans-serif|monospace|cursive|fantasy|system-ui|ui-serif|ui-sans-serif|ui-monospace|emoji|math|fangsong)$/i;
  const weightOf = (w) => { w = String(w ?? '').trim().toLowerCase(); if (!w) return 0; if (w === 'normal') return 400; if (w === 'bold') return 700; const n = parseInt(w, 10); return n >= 1 && n <= 1000 ? n : 0; };
  const italicOf = (st) => { st = String(st ?? '').trim().toLowerCase(); return !st ? -1 : st === 'italic' || st.startsWith('oblique') ? 1 : 0; };
  const unquote = (f) => String(f).trim().replace(/^(['"])(.*)\1$/, '$2');
  class FontFace {
    constructor(family, source, desc) {
      desc = desc || {};
      this.family = unquote(family); this.style = desc.style || 'normal'; this.weight = String(desc.weight || 'normal');
      this.stretch = desc.stretch || 'normal'; this.unicodeRange = desc.unicodeRange || 'U+0-10FFFF'; this.display = desc.display || 'auto';
      this.featureSettings = 'normal'; this.variant = 'normal';
      this.status = 'unloaded'; this._src = source; this._desc = desc;
      this.loaded = new Promise((res, rej) => { this._res = res; this._rej = rej; });
      this.loaded.catch(() => {});
      if (typeof source !== 'string') this.load();   // binary data loads at once
    }
    load() {
      if (this.status !== 'unloaded') return this.loaded;
      this.status = 'loading';
      let bytes = null;
      const src = this._src;
      if (src instanceof ArrayBuffer) bytes = new Uint8Array(src);
      else if (ArrayBuffer.isView(src)) bytes = new Uint8Array(src.buffer, src.byteOffset, src.byteLength);
      else {
        const re = /url\(\s*(['"]?)([^'")]+)\1\s*\)(\s*format\(\s*(['"]?)([^'")]+)\4\s*\))?/g;
        let m;
        while (!bytes && (m = re.exec(String(src)))) {
          if (m[5] && /woff2/i.test(m[5])) { I.logOnce('font:woff2', 'font: WOFF2 fonts are not supported yet'); continue; }
          bytes = I.readBytes(I.resolveUrl(m[2]));
          if (!bytes) I.logOnce('font:' + m[2], 'font: cannot load ' + m[2]);
        }
      }
      const id = bytes ? C2D.addFont(this.family, bytes, weightOf(this._desc.weight), italicOf(this._desc.style)) : -1;
      if (id >= 0) {
        this.status = 'loaded';
        if (I.fontsChanged) I.fontsChanged();
        this._res(this);
      } else {
        this.status = 'error';
        const D = G.DOMException;
        this._rej(D ? new D('A network error occurred.', 'NetworkError') : new Error('A network error occurred.'));
      }
      return this.loaded;
    }
  }
  G.FontFace = FontFace;
  class FontFaceSet extends G.EventTarget {
    constructor() { super(); this._faces = new Set(); this.onloading = null; this.onloadingdone = null; this.onloadingerror = null; }
    get status() { for (const f of this._faces) if (f.status === 'loading') return 'loading'; return 'loaded'; }
    get ready() { return Promise.resolve(this); }
    get size() { return this._faces.size; }
    add(f) { this._faces.add(f); if (f.status === 'unloaded') this._unloaded = true; return this; }
    delete(f) { return this._faces.delete(f); }
    has(f) { return this._faces.has(f); }
    clear() { this._faces.clear(); }
    _matching(font) {
      const p = I.parseCssFont(font);
      if (!p) throw new (G.DOMException || Error)('Could not resolve \'' + font + '\' as a font.', 'SyntaxError');
      const fams = p.families.split(',').map(unquote).filter((f) => f && !GENERIC.test(f)).map((f) => f.toLowerCase());
      return [...this._faces].filter((f) => fams.includes(f.family.toLowerCase()));
    }
    // true when no face the font needs is still to be loaded
    check(font) { return this._matching(font).every((f) => f.status === 'loaded' || f.status === 'error'); }
    load(font) {
      let faces;
      try { faces = this._matching(font); } catch (e) { return Promise.reject(e); }
      return Promise.all(faces.map((f) => f.load().catch(() => null))).then(() => faces.filter((f) => f.status === 'loaded'));
    }
    forEach(fn, t) { this._faces.forEach((f) => fn.call(t, f, f, this)); }
    values() { return this._faces.values(); } keys() { return this._faces.values(); } entries() { return [...this._faces].map((f) => [f, f])[Symbol.iterator](); }
    [Symbol.iterator]() { return this._faces.values(); }
  }
  G.FontFaceSet = FontFaceSet;
  G.document.fonts = new FontFaceSet();
  // Faces added by script load when text first uses their family, as in Chrome (canvas2d.js calls
  // this from ctx.font and the text methods). Local files load at once, so that text already
  // uses the face.
  I.fontsUse = (families) => {
    const set = G.document.fonts;
    if (!set._unloaded) return;
    const fams = String(families).split(',').map((f) => unquote(f).toLowerCase());
    let left = false;
    for (const f of set._faces) {
      if (f.status !== 'unloaded') continue;
      if (fams.includes(f.family.toLowerCase())) f.load(); else left = true;
    }
    set._unloaded = left;
  };
  // @font-face rules from <style> elements (MV's Graphics.loadFont)
  I.onCssText = (css) => {
    const re = /@font-face\s*\{([^}]*)\}/g;
    let m;
    while ((m = re.exec(css))) {
      const fam = /font-family\s*:\s*(['"]?)([^;'"]+)\1/.exec(m[1]);
      const src = /url\(\s*(['"]?)([^'")]+)\1\s*\)/.exec(m[1]);
      const wt = /font-weight\s*:\s*([^;]+)/.exec(m[1]), st = /font-style\s*:\s*([^;]+)/.exec(m[1]);
      if (fam) {
        // CSS faces load at once (local files), so text drawn right after the stylesheet uses them
        const f = new FontFace(fam[2].trim(), src ? 'url(' + src[2] + ')' : '', { weight: wt ? wt[1].trim() : undefined, style: st ? st[1].trim() : undefined });
        G.document.fonts.add(f);
        if (src) f.load();
      }
    }
  };

  // ---------------------------------------------------------------- observers, workers
  const Observer = class { constructor(cb) { this._cb = cb; } observe() {} unobserve() {} disconnect() {} takeRecords() { return []; } };
  G.MutationObserver = Observer; G.ResizeObserver = Observer; G.IntersectionObserver = Observer; G.PerformanceObserver = Observer;
  delete G.Worker;   // absent (effekseer/vorbisdecoder are substituted, DESIGN 5.7); libraries test 'Worker' in window
  G.MessageChannel = class MessageChannel {
    constructor() {
      const mk = () => { const p = new G.EventTarget(); p.onmessage = null; p.start = () => {}; p.close = () => {}; return p; };
      this.port1 = mk(); this.port2 = mk();
      const link = (a, b) => { a.postMessage = (data) => I.queueTask(() => I.fire(b, 'message', { data })); };
      link(this.port1, this.port2); link(this.port2, this.port1);
    }
  };
  G.postMessage = function postMessage(data) { I.queueTask(() => I.fire(G, 'message', { data, origin: 'file://', source: G })); };
})();
