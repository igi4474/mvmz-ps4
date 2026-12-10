// Prelude 3/11: URLs, text codecs, Blob/File/FileReader, XMLHttpRequest, fetch.
// Game files are local: location is file://<game folder>/index.html, as in NW.js. A request
// for a missing file fails like NW.js does (XHR: 'error' event with status 0; fetch: rejects).
(() => {
  'use strict';
  const I = globalThis.__mvmzI, G = I.G, H = I.H;

  // ---------------------------------------------------------------- URLs
  const encPath = (p) => p.split('/').map((c) => encodeURIComponent(c).replace(/%3A/gi, ':')).join('/');
  const BASE = 'file://' + encPath(H.gameDir) + '/';
  I.BASE = BASE;
  const ROOT_PATH = H.gameDir;   // real folder of index.html

  function splitUrl(u) {
    const m = /^([a-zA-Z][\w+.-]*:)(\/\/([^/?#]*))?([^?#]*)(\?[^#]*)?(#.*)?$/.exec(u);
    return m ? { protocol: m[1].toLowerCase(), host: m[3] || '', path: m[4] || '', search: m[5] || '', hash: m[6] || '', hasAuthority: m[2] !== undefined } : null;
  }
  function removeDots(path) {
    const out = [];
    const segs = path.split('/');
    for (let i = 0; i < segs.length; i++) {
      const s = segs[i];
      if (s === '..') { if (out.length > 1) out.pop(); if (i === segs.length - 1) out.push(''); }
      else if (s === '.') { if (i === segs.length - 1) out.push(''); }
      else out.push(s);
    }
    return out.join('/');
  }
  // Resolves u against base (default: the document's URL) like a browser, for hierarchical URLs.
  function resolveUrl(u, base) {
    u = String(u).trim().replace(/\\/g, '/');
    if (/^(blob|data|about|javascript):/i.test(u)) return u;
    const abs = /^[a-zA-Z][\w+.-]*:/.test(u);
    if (abs) { const p = splitUrl(u); return p && p.hasAuthority ? p.protocol + '//' + p.host + removeDots(p.path || '/') + p.search + p.hash : u; }
    const b = splitUrl(base || BASE);
    if (!b) return u;
    if (u.startsWith('//')) return resolveUrl(b.protocol + u);
    if (u === '') return b.protocol + '//' + b.host + b.path + b.search;
    if (u[0] === '#') return b.protocol + '//' + b.host + b.path + b.search + u;
    if (u[0] === '?') return b.protocol + '//' + b.host + b.path + u;
    const m = /^([^?#]*)(.*)$/.exec(u);
    const path = m[1][0] === '/' ? m[1] : b.path.slice(0, b.path.lastIndexOf('/') + 1) + m[1];
    return b.protocol + '//' + b.host + removeDots(path) + m[2];
  }
  I.resolveUrl = resolveUrl;
  // file URL -> {rel} (inside the game folder) or {abs} (elsewhere), null for other schemes
  function fileOf(url) {
    const p = splitUrl(url);
    if (!p || p.protocol !== 'file:') return null;
    let path = p.path;
    try { path = decodeURIComponent(path); } catch (_) {}
    if (path.startsWith(ROOT_PATH + '/')) return { rel: path.slice(ROOT_PATH.length + 1), abs: path };
    return { rel: null, abs: path };
  }
  I.fileOf = fileOf;

  class URLSearchParams {
    constructor(init) {
      this._p = [];
      if (typeof init === 'string') {
        for (const kv of init.replace(/^\?/, '').split('&')) {
          if (!kv) continue;
          const i = kv.indexOf('='), dec = (s) => { try { return decodeURIComponent(s.replace(/\+/g, ' ')); } catch (_) { return s; } };
          this._p.push(i < 0 ? [dec(kv), ''] : [dec(kv.slice(0, i)), dec(kv.slice(i + 1))]);
        }
      } else if (init && typeof init === 'object') {
        for (const [k, v] of (Array.isArray(init) ? init : Object.entries(init))) this._p.push([String(k), String(v)]);
      }
    }
    get(k) { const e = this._p.find((p) => p[0] === k); return e ? e[1] : null; }
    getAll(k) { return this._p.filter((p) => p[0] === k).map((p) => p[1]); }
    has(k) { return this._p.some((p) => p[0] === k); }
    set(k, v) { this.delete(k); this._p.push([String(k), String(v)]); }
    append(k, v) { this._p.push([String(k), String(v)]); }
    delete(k) { this._p = this._p.filter((p) => p[0] !== k); }
    forEach(fn, t) { for (const [k, v] of this._p) fn.call(t, v, k, this); }
    keys() { return this._p.map((p) => p[0])[Symbol.iterator](); }
    values() { return this._p.map((p) => p[1])[Symbol.iterator](); }
    entries() { return this._p.map((p) => p.slice())[Symbol.iterator](); }
    [Symbol.iterator]() { return this.entries(); }
    toString() { return this._p.map(([k, v]) => encodeURIComponent(k) + '=' + encodeURIComponent(v)).join('&'); }
  }
  G.URLSearchParams = URLSearchParams;

  const blobStore = new Map();
  let blobSeq = 0;
  class URL {
    constructor(u, base) {
      const href = resolveUrl(u, base !== undefined ? resolveUrl(String(base)) : undefined);
      const p = splitUrl(href);
      if (!p) throw new TypeError("Failed to construct 'URL': Invalid URL");
      this.href = href;
      this.protocol = p.protocol; this.host = p.host; this.hostname = p.host.replace(/:\d+$/, '');
      this.port = (/:(\d+)$/.exec(p.host) || [])[1] || '';
      this.pathname = p.path || (p.hasAuthority ? '/' : ''); this.search = p.search; this.hash = p.hash;
      this.origin = p.protocol === 'file:' ? 'null' : p.hasAuthority ? p.protocol + '//' + p.host : 'null';
      this.username = ''; this.password = '';
      this.searchParams = new URLSearchParams(p.search);
    }
    toString() { return this.href; }
    toJSON() { return this.href; }
    static createObjectURL(b) {
      const u = 'blob:null/' + (++blobSeq).toString(16).padStart(8, '0') + '-mvmz';
      blobStore.set(u, b);
      return u;
    }
    static revokeObjectURL(u) { blobStore.delete(String(u)); }
  }
  G.URL = URL; G.webkitURL = URL;

  // ---------------------------------------------------------------- text
  const bytesOf = (b) => {
    if (b instanceof ArrayBuffer) return new Uint8Array(b);
    if (ArrayBuffer.isView(b)) return new Uint8Array(b.buffer, b.byteOffset, b.byteLength);
    if (b == null) return new Uint8Array(0);
    throw new TypeError('The provided value is not of type (ArrayBuffer or ArrayBufferView)');
  };
  I.bytesOf = bytesOf;
  class TextDecoder {
    constructor(label, opts) {
      const l = String(label === undefined ? 'utf-8' : label).toLowerCase().trim();
      if (l === 'utf-8' || l === 'utf8' || l === 'unicode-1-1-utf-8') this.encoding = 'utf-8';
      else if (l === 'utf-16le' || l === 'utf-16') this.encoding = 'utf-16le';
      else if (l === 'latin1' || l === 'iso-8859-1' || l === 'ascii' || l === 'us-ascii' || l === 'windows-1252') this.encoding = 'windows-1252';
      else throw new RangeError("Failed to construct 'TextDecoder': The encoding label provided ('" + label + "') is invalid.");
      this.fatal = !!(opts && opts.fatal); this.ignoreBOM = !!(opts && opts.ignoreBOM);
    }
    decode(input) {
      const u8 = bytesOf(input);
      if (this.encoding === 'utf-8') return H.utf8Decode(u8.buffer, u8.byteOffset, u8.byteLength, this.ignoreBOM);
      if (this.encoding === 'utf-16le') return H.utf16leDecode(u8.buffer, u8.byteOffset, u8.byteLength, this.ignoreBOM);
      let s = '';
      for (let i = 0; i < u8.length; i += 8192) s += String.fromCharCode.apply(null, u8.subarray(i, i + 8192));
      return s;
    }
  }
  class TextEncoder {
    get encoding() { return 'utf-8'; }
    encode(s) { return new Uint8Array(H.utf8Encode(s === undefined ? '' : String(s))); }
    encodeInto(s, dest) { const b = this.encode(s), n = Math.min(b.length, dest.length); dest.set(b.subarray(0, n)); return { read: s.length, written: n }; }
  }
  G.TextDecoder = TextDecoder; G.TextEncoder = TextEncoder;
  const utf8 = new TextDecoder(), enc = new TextEncoder();
  I.utf8 = (b) => utf8.decode(b);

  const B64 = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/';
  const B64I = new Int16Array(128).fill(-1);
  for (let i = 0; i < 64; i++) B64I[B64.charCodeAt(i)] = i;
  B64I[45] = 62; B64I[95] = 63;   // base64url
  function b64ToBytes(s) {
    s = String(s).replace(/[\t\n\f\r ]+/g, '').replace(/=+$/, '');
    const out = new Uint8Array((s.length * 3) >> 2);
    let bits = 0, n = 0, o = 0;
    for (let i = 0; i < s.length; i++) {
      const c = s.charCodeAt(i), v = c < 128 ? B64I[c] : -1;
      if (v < 0) { const e = new Error("Failed to execute 'atob' on 'Window': The string to be decoded is not correctly encoded."); e.name = 'InvalidCharacterError'; throw e; }
      bits = (bits << 6) | v; n += 6;
      if (n >= 8) { n -= 8; out[o++] = (bits >> n) & 255; }
    }
    return out.subarray(0, o);
  }
  function bytesToB64(b) {
    let o = '';
    for (let i = 0; i < b.length; i += 3) {
      const x = b[i], y = b[i + 1], z = b[i + 2];
      o += B64[x >> 2] + B64[((x & 3) << 4) | ((y || 0) >> 4)] + (i + 1 < b.length ? B64[((y & 15) << 2) | ((z || 0) >> 6)] : '=') + (i + 2 < b.length ? B64[z & 63] : '=');
    }
    return o;
  }
  I.b64ToBytes = b64ToBytes; I.bytesToB64 = bytesToB64;
  G.atob = function atob(s) { const b = b64ToBytes(s); let r = ''; for (let i = 0; i < b.length; i += 8192) r += String.fromCharCode.apply(null, b.subarray(i, i + 8192)); return r; };
  G.btoa = function btoa(s) {
    s = String(s); const b = new Uint8Array(s.length);
    for (let i = 0; i < s.length; i++) { const c = s.charCodeAt(i); if (c > 255) { const e = new Error("Failed to execute 'btoa' on 'Window': The string to be encoded contains characters outside of the Latin1 range."); e.name = 'InvalidCharacterError'; throw e; } b[i] = c; }
    return bytesToB64(b);
  };

  // ---------------------------------------------------------------- Blob, File, FileReader
  class Blob {
    constructor(parts, opts) {
      const chunks = [];
      for (const p of parts || []) {
        if (p instanceof Blob) chunks.push(p._bytes);
        else if (p instanceof ArrayBuffer || ArrayBuffer.isView(p)) chunks.push(bytesOf(p).slice());
        else chunks.push(enc.encode(String(p)));
      }
      let n = 0; for (const c of chunks) n += c.length;
      const b = new Uint8Array(n); let o = 0;
      for (const c of chunks) { b.set(c, o); o += c.length; }
      this._bytes = b; this.type = opts && opts.type ? String(opts.type).toLowerCase() : '';
    }
    get size() { return this._bytes.length; }
    slice(a, b, type) { const r = new Blob([]); r._bytes = this._bytes.slice(a, b); r.type = type || ''; return r; }
    arrayBuffer() { return Promise.resolve(this._bytes.slice().buffer); }
    text() { return Promise.resolve(utf8.decode(this._bytes)); }
    stream() { return byteStream(this._bytes); }
  }
  class File extends Blob {
    constructor(parts, name, opts) { super(parts, opts); this.name = String(name); this.lastModified = (opts && opts.lastModified) || Date.now(); }
  }
  G.Blob = Blob; G.File = File;

  class FileReader extends G.EventTarget {
    constructor() { super(); this.readyState = 0; this.result = null; this.error = null; }
    _read(blob, how) {
      this.readyState = 1;
      I.queueTask(() => {
        const b = blob._bytes;
        this.result = how === 'buffer' ? b.slice().buffer : how === 'text' ? utf8.decode(b)
          : how === 'binary' ? G.atob(bytesToB64(b)) : 'data:' + (blob.type || 'application/octet-stream') + ';base64,' + bytesToB64(b);
        this.readyState = 2;
        I.fire(this, 'load'); I.fire(this, 'loadend');
      });
    }
    readAsArrayBuffer(b) { this._read(b, 'buffer'); }
    readAsText(b) { this._read(b, 'text'); }
    readAsDataURL(b) { this._read(b, 'dataurl'); }
    readAsBinaryString(b) { this._read(b, 'binary'); }
    abort() {}
  }
  FileReader.EMPTY = 0; FileReader.LOADING = 1; FileReader.DONE = 2;
  G.FileReader = FileReader;

  // ---------------------------------------------------------------- reading URLs
  function dataUrlBytes(u) {
    const i = u.indexOf(',');
    if (i < 0) return null;
    const meta = u.slice(5, i), body = u.slice(i + 1);
    if (/;base64$/i.test(meta)) return b64ToBytes(decodeURIComponent(body));
    return enc.encode(decodeURIComponent(body));
  }
  // url -> Uint8Array, or null if it cannot be read
  function readBytes(url) {
    const u = resolveUrl(url);
    if (u.startsWith('blob:')) { const b = blobStore.get(u); return b ? b._bytes : null; }
    if (u.startsWith('data:')) { try { return dataUrlBytes(u); } catch (_) { return null; } }
    const f = fileOf(u);
    if (!f) { I.logOnce('net:' + u, 'net: only local files can be loaded: ' + u); return null; }
    let ab = null;
    if (f.rel !== null) ab = H.readFile(f.rel, false);
    else { try { ab = H.fsRead(f.abs, false); } catch (_) {} }
    return ab ? new Uint8Array(ab) : null;
  }
  I.readBytes = readBytes;
  I.blobStore = blobStore;

  function byteStream(bytes) {
    let sent = false;
    return {
      locked: false,
      getReader() {
        return {
          read: () => new Promise((res) => I.queueTask(() => {
            if (sent || !bytes) res({ done: true, value: undefined });
            else { sent = true; res({ done: false, value: bytes.slice() }); }
          })),
          cancel() { sent = true; return Promise.resolve(); }, releaseLock() {}, closed: Promise.resolve(),
        };
      },
      cancel() { sent = true; return Promise.resolve(); },
    };
  }

  // ---------------------------------------------------------------- XMLHttpRequest
  class XMLHttpRequestEventTarget extends G.EventTarget {}
  class XMLHttpRequest extends XMLHttpRequestEventTarget {
    constructor() {
      super();
      this.readyState = 0; this.status = 0; this.statusText = ''; this.responseURL = '';
      this.responseType = ''; this.timeout = 0; this.withCredentials = false;
      this._response = null; this._text = ''; this._mime = null; this._sent = false;
      this.upload = new XMLHttpRequestEventTarget();
    }
    get response() { return this.responseType === '' || this.responseType === 'text' ? this._text : this._response; }
    get responseText() {
      if (this.responseType !== '' && this.responseType !== 'text') throw new Error("Failed to read the 'responseText' property from 'XMLHttpRequest': The value is only accessible if the object's 'responseType' is '' or 'text' (was '" + this.responseType + "').");
      return this._text;
    }
    get responseXML() { return null; }
    open(method, url, async) {
      this._method = String(method).toUpperCase(); this._url = resolveUrl(url);
      this._async = async === undefined ? true : !!async;
      this.readyState = 1; this._sent = false; this._aborted = false; this.status = 0;
      I.fire(this, 'readystatechange');
    }
    overrideMimeType(m) { this._mime = m; }
    setRequestHeader() {}
    getResponseHeader(name) {
      if (this.readyState < 2 || this.status !== 200) return null;
      if (/^content-type$/i.test(name)) return this._mime || 'application/octet-stream';
      if (/^content-length$/i.test(name)) return String(this._length || 0);
      return null;
    }
    getAllResponseHeaders() { return this.readyState >= 2 && this.status === 200 ? 'content-length: ' + (this._length || 0) + '\r\n' : ''; }
    abort() { this._aborted = true; if (this.readyState > 1) { this.readyState = 0; I.fire(this, 'abort'); I.fire(this, 'loadend'); } }
    send() {
      if (this.readyState !== 1 || this._sent) throw new Error("Failed to execute 'send' on 'XMLHttpRequest': The object's state must be OPENED.");
      this._sent = true;
      if (this._method !== 'GET' && this._method !== 'HEAD') I.logOnce('xhr:' + this._method, 'xhr: ' + this._method + ' requests are not supported (local files only)');
      const finish = () => {
        if (this._aborted) return;
        const bytes = this._method === 'GET' || this._method === 'HEAD' ? readBytes(this._url) : null;
        this.responseURL = this._url;
        if (!bytes) {
          // NW.js on a missing local file: network error
          this.status = 0; this.readyState = 4;
          I.fire(this, 'readystatechange'); I.fire(this, 'error'); I.fire(this, 'loadend');
          return;
        }
        this.status = 200; this.statusText = 'OK'; this._length = bytes.length;
        const t = this.responseType;
        try {
          if (t === 'arraybuffer') this._response = bytes.slice().buffer;
          else if (t === 'blob') this._response = new Blob([bytes], { type: this._mime || '' });
          else if (t === 'json') { try { this._response = JSON.parse(utf8.decode(bytes)); } catch (_) { this._response = null; } }
          else if (t === 'document') { this._response = null; I.logOnce('xhr:document', 'xhr: responseType "document" is not supported'); }
          else this._text = utf8.decode(bytes);
        } catch (e) { I.reportError(e); }
        this.readyState = 2; I.fire(this, 'readystatechange');
        this.readyState = 3; I.fire(this, 'readystatechange');
        this.readyState = 4; I.fire(this, 'readystatechange');
        const prog = { lengthComputable: true, loaded: bytes.length, total: bytes.length };
        I.dispatch(this, new G.ProgressEvent('progress', prog));
        I.dispatch(this, new G.ProgressEvent('load', prog));
        I.dispatch(this, new G.ProgressEvent('loadend', prog));
      };
      if (this._async) { I.fire(this, 'loadstart'); I.queueTask(finish); } else finish();
    }
  }
  XMLHttpRequest.UNSENT = 0; XMLHttpRequest.OPENED = 1; XMLHttpRequest.HEADERS_RECEIVED = 2; XMLHttpRequest.LOADING = 3; XMLHttpRequest.DONE = 4;
  G.XMLHttpRequest = XMLHttpRequest;
  G.XMLHttpRequestEventTarget = XMLHttpRequestEventTarget;

  // ---------------------------------------------------------------- fetch
  class Headers {
    constructor(init) { this._h = new Map(); if (init) for (const [k, v] of (init instanceof Headers ? init.entries() : Array.isArray(init) ? init : Object.entries(init))) this.append(k, v); }
    get(k) { const v = this._h.get(String(k).toLowerCase()); return v === undefined ? null : v; }
    has(k) { return this._h.has(String(k).toLowerCase()); }
    set(k, v) { this._h.set(String(k).toLowerCase(), String(v)); }
    append(k, v) { const key = String(k).toLowerCase(); this._h.set(key, this._h.has(key) ? this._h.get(key) + ', ' + v : String(v)); }
    delete(k) { this._h.delete(String(k).toLowerCase()); }
    forEach(fn, t) { for (const [k, v] of this._h) fn.call(t, v, k, this); }
    entries() { return this._h.entries(); } keys() { return this._h.keys(); } values() { return this._h.values(); }
    [Symbol.iterator]() { return this._h.entries(); }
  }
  G.Headers = Headers;
  class Response {
    constructor(body, init) {
      this._bytes = body == null ? null : body instanceof Uint8Array ? body : typeof body === 'string' ? enc.encode(body) : body instanceof Blob ? body._bytes : bytesOf(body);
      this.status = init && init.status !== undefined ? init.status : 200;
      this.statusText = (init && init.statusText) || (this.status === 200 ? 'OK' : '');
      this.ok = this.status >= 200 && this.status < 300;
      this.headers = new Headers(init && init.headers);
      this.url = (init && init.url) || ''; this.type = 'basic'; this.redirected = false; this.bodyUsed = false;
    }
    _take() {
      if (this.bodyUsed) return Promise.reject(new TypeError("Failed to execute 'arrayBuffer' on 'Response': body stream already read"));
      this.bodyUsed = true;
      return Promise.resolve(this._bytes || new Uint8Array(0));
    }
    arrayBuffer() { return this._take().then((b) => b.slice().buffer); }
    text() { return this._take().then((b) => utf8.decode(b)); }
    json() { return this.text().then(JSON.parse); }
    blob() { return this._take().then((b) => new Blob([b])); }
    clone() { const r = new Response(this._bytes, { status: this.status, headers: this.headers }); r.url = this.url; return r; }
    get body() {
      if (this._body === undefined) { const b = this._bytes; this._body = b ? byteStream(b) : null; this.bodyUsed = true; }
      return this._body;
    }
  }
  G.Response = Response;
  class Request {
    constructor(input, init) { this.url = resolveUrl(input instanceof Request ? input.url : input); this.method = ((init && init.method) || 'GET').toUpperCase(); this.headers = new Headers(init && init.headers); }
  }
  G.Request = Request;
  G.fetch = function fetch(input, init) {
    const url = resolveUrl(input instanceof Request ? input.url : typeof input === 'object' && input ? input.href || input.url : input);
    return new Promise((resolve, reject) => {
      I.queueTask(() => {
        const bytes = readBytes(url);
        if (!bytes) { reject(new TypeError('Failed to fetch')); return; }
        const r = new Response(bytes, { status: 200 });
        r.url = url;
        r.headers.set('content-length', String(bytes.length));
        resolve(r);
      });
    });
  };
  G.AbortController = class AbortController { constructor() { this.signal = new G.EventTarget(); this.signal.aborted = false; } abort() { this.signal.aborted = true; I.fire(this.signal, 'abort'); } };
  G.AbortSignal = G.EventTarget;
})();
