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
  // Fonts report loaded at once; text is drawn from Phase 3 on (FreeType, DESIGN 5.10).
  class FontFace {
    constructor(family, source, desc) {
      this.family = String(family); this.style = (desc && desc.style) || 'normal'; this.weight = (desc && desc.weight) || 'normal';
      this.display = 'auto'; this.status = 'unloaded'; this._src = source;
      this.loaded = new Promise((res) => { this._res = res; });
    }
    load() { this.status = 'loaded'; this._res(this); return this.loaded; }
  }
  G.FontFace = FontFace;
  class FontFaceSet extends G.EventTarget {
    constructor() { super(); this._faces = new Set(); this.status = 'loaded'; this.onloading = null; this.onloadingdone = null; this.onloadingerror = null; }
    get ready() { return Promise.resolve(this); }
    get size() { return this._faces.size; }
    add(f) { this._faces.add(f); if (f.status === 'unloaded') f.load(); return this; }
    delete(f) { return this._faces.delete(f); }
    has(f) { return this._faces.has(f); }
    clear() { this._faces.clear(); }
    check() { return true; }
    load(font) { return Promise.resolve([...this._faces]); }
    forEach(fn, t) { this._faces.forEach((f) => fn.call(t, f, f, this)); }
    values() { return this._faces.values(); } entries() { return [...this._faces].map((f) => [f, f])[Symbol.iterator](); }
    [Symbol.iterator]() { return this._faces.values(); }
  }
  G.FontFaceSet = FontFaceSet;
  G.document.fonts = new FontFaceSet();
  // @font-face rules from <style> elements (MV's Graphics.loadFont)
  I.onCssText = (css) => {
    const re = /@font-face\s*\{([^}]*)\}/g;
    let m;
    while ((m = re.exec(css))) {
      const fam = /font-family\s*:\s*(['"]?)([^;'"]+)\1/.exec(m[1]);
      const src = /url\(\s*(['"]?)([^'")]+)\1\s*\)/.exec(m[1]);
      if (fam) G.document.fonts.add(new FontFace(fam[2].trim(), src ? 'url(' + src[2] + ')' : ''));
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
