// Prelude 10/11: the NW.js / Node.js side MV and MZ see (DESIGN 5.8): require('fs' | 'path' | 'os'
// | 'events' | 'util' | 'nw.gui'), process, Buffer, nw, global. Files go through the native fs
// (src/nwjs/fs.c), confined to the game folder. Platform: win32, since games and plugins are
// made and tested on Windows.
(() => {
  'use strict';
  const I = globalThis.__mvmzI, G = I.G, H = I.H;
  const INDEX_DIR = H.gameDir;                                          // index.html's folder
  const ROOT = /\/www$/.test(INDEX_DIR) ? INDEX_DIR.slice(0, -4) : INDEX_DIR;   // package.json's folder
  const MAIN = INDEX_DIR + '/index.html';

  // ---------------------------------------------------------------- events
  class EventEmitter {
    constructor() { Object.defineProperty(this, '_ev', { value: new Map(), writable: true }); this._max = 10; }
    _list(n) { if (!this._ev) Object.defineProperty(this, '_ev', { value: new Map() }); let l = this._ev.get(n); if (!l) this._ev.set(n, l = []); return l; }
    on(n, fn) { this._list(n).push({ fn, once: false }); return this; }
    addListener(n, fn) { return this.on(n, fn); }
    prependListener(n, fn) { this._list(n).unshift({ fn, once: false }); return this; }
    once(n, fn) { this._list(n).push({ fn, once: true }); return this; }
    off(n, fn) { const l = this._list(n), i = l.findIndex((e) => e.fn === fn); if (i >= 0) l.splice(i, 1); return this; }
    removeListener(n, fn) { return this.off(n, fn); }
    removeAllListeners(n) { if (n === undefined) this._ev.clear(); else this._ev.delete(n); return this; }
    emit(n, ...args) {
      const l = this._ev && this._ev.get(n);
      if (!l || !l.length) { if (n === 'error') throw args[0] instanceof Error ? args[0] : new Error('Unhandled error. (' + args[0] + ')'); return false; }
      for (const e of l.slice()) { if (e.once) this.off(n, e.fn); e.fn.apply(this, args); }
      return true;
    }
    listeners(n) { return this._list(n).map((e) => e.fn); }
    rawListeners(n) { return this.listeners(n); }
    listenerCount(n) { return this._list(n).length; }
    eventNames() { return [...this._ev.keys()].filter((k) => this._ev.get(k).length); }
    setMaxListeners(n) { this._max = n; return this; }
    getMaxListeners() { return this._max; }
  }
  EventEmitter.EventEmitter = EventEmitter;
  EventEmitter.defaultMaxListeners = 10;

  // ---------------------------------------------------------------- path (posix; '\' read as '/')
  const fixSep = (p) => String(p).replace(/\\/g, '/');
  function normalizeArray(parts, abs) {
    const out = [];
    for (const p of parts) {
      if (!p || p === '.') continue;
      if (p === '..') { if (out.length && out[out.length - 1] !== '..') out.pop(); else if (!abs) out.push('..'); }
      else out.push(p);
    }
    return out;
  }
  const path = {
    sep: '/', delimiter: ':',
    normalize(p) {
      p = fixSep(p);
      if (p === '') return '.';
      const abs = p[0] === '/', trail = p.endsWith('/');
      let r = normalizeArray(p.split('/'), abs).join('/');
      if (!r && !abs) r = '.';
      if (r && trail) r += '/';
      return (abs ? '/' : '') + r;
    },
    join(...a) { const j = a.map(fixSep).filter((x) => x !== '').join('/'); return j ? path.normalize(j) : '.'; },
    resolve(...a) {
      let r = '';
      for (let i = a.length - 1; i >= 0 && r[0] !== '/'; i--) { const p = fixSep(a[i]); if (p) r = p + (r ? '/' + r : ''); }
      if (r[0] !== '/') r = process.cwd() + (r ? '/' + r : '');
      const n = '/' + normalizeArray(r.split('/'), true).join('/');
      return n;
    },
    isAbsolute(p) { p = fixSep(p); return p[0] === '/' || /^[a-zA-Z]:\//.test(p); },
    dirname(p) {
      p = fixSep(p);
      if (!p) return '.';
      const e = p.replace(/\/+$/, '');
      if (!e) return '/';
      const i = e.lastIndexOf('/');
      return i < 0 ? '.' : i === 0 ? '/' : e.slice(0, i);
    },
    basename(p, ext) { const b = fixSep(p).replace(/\/+$/, '').split('/').pop() || ''; return ext && b.endsWith(ext) && b !== ext ? b.slice(0, -ext.length) : b; },
    extname(p) { const b = path.basename(p), i = b.lastIndexOf('.'); return i <= 0 ? '' : b.slice(i); },
    relative(from, to) {
      const f = path.resolve(from).split('/').filter(Boolean), t = path.resolve(to).split('/').filter(Boolean);
      let i = 0;
      while (i < f.length && i < t.length && f[i] === t[i]) i++;
      return f.slice(i).map(() => '..').concat(t.slice(i)).join('/');
    },
    parse(p) {
      p = fixSep(p);
      const root = p[0] === '/' ? '/' : '', base = path.basename(p), ext = path.extname(p);
      let dir = path.dirname(p); if (dir === '.' && !p.includes('/')) dir = '';
      return { root, dir, base, ext, name: ext ? base.slice(0, -ext.length) : base };
    },
    format(o) { const dir = o.dir || o.root || '', base = o.base || (o.name || '') + (o.ext || ''); return dir ? (dir.endsWith('/') ? dir + base : dir + '/' + base) : base; },
    toNamespacedPath(p) { return p; },
  };
  path.posix = path; path.win32 = path;

  // ---------------------------------------------------------------- Buffer
  const utf8dec = new G.TextDecoder(), utf8enc = new G.TextEncoder();
  const ENCODINGS = ['utf8', 'utf-8', 'base64', 'base64url', 'hex', 'latin1', 'binary', 'ascii', 'ucs2', 'ucs-2', 'utf16le', 'utf-16le'];
  const normEnc = (e) => {
    e = (e || 'utf8').toLowerCase();
    if (!ENCODINGS.includes(e)) { const err = new TypeError('Unknown encoding: ' + e); err.code = 'ERR_UNKNOWN_ENCODING'; throw err; }
    return e === 'utf-8' ? 'utf8' : e === 'binary' ? 'latin1' : e === 'ucs-2' || e === 'ucs2' || e === 'utf-16le' ? 'utf16le' : e;
  };
  class Buffer extends Uint8Array {
    static from(v, encOrOffset, len) {
      if (typeof v === 'string') return Buffer._fromString(v, encOrOffset);
      if (v instanceof ArrayBuffer) return new Buffer(v, encOrOffset || 0, len === undefined ? v.byteLength - (encOrOffset || 0) : len);
      if (ArrayBuffer.isView(v) || Array.isArray(v)) { const b = new Buffer(v.length); b.set(v); return b; }
      if (v && v.type === 'Buffer' && Array.isArray(v.data)) return Buffer.from(v.data);
      throw new TypeError('The first argument must be of type string or an instance of Buffer, ArrayBuffer, or Array or an Array-like Object.');
    }
    static _fromString(s, enc) {
      enc = normEnc(enc);
      if (enc === 'utf8') { const u = utf8enc.encode(s); return new Buffer(u.buffer, 0, u.length); }
      if (enc === 'base64' || enc === 'base64url') { const u = I.b64ToBytes(s.replace(/[^A-Za-z0-9+/\-_]/g, '')); return Buffer.from(u); }
      if (enc === 'hex') { const n = s.length >> 1, b = new Buffer(n); for (let i = 0; i < n; i++) { const v = parseInt(s.substr(i * 2, 2), 16); if (Number.isNaN(v)) return b.subarray(0, i); b[i] = v; } return b; }
      if (enc === 'utf16le') { const b = new Buffer(s.length * 2); for (let i = 0; i < s.length; i++) { const c = s.charCodeAt(i); b[2 * i] = c & 255; b[2 * i + 1] = c >> 8; } return b; }
      const b = new Buffer(s.length); for (let i = 0; i < s.length; i++) b[i] = s.charCodeAt(i) & 255; return b;
    }
    static alloc(n, fill, enc) { const b = new Buffer(n); if (fill !== undefined) b.fill(typeof fill === 'string' ? Buffer.from(fill, enc)[0] || 0 : fill); return b; }
    static allocUnsafe(n) { return new Buffer(n); }
    static allocUnsafeSlow(n) { return new Buffer(n); }
    static isBuffer(b) { return b instanceof Buffer; }
    static isEncoding(e) { return ENCODINGS.includes(String(e).toLowerCase()); }
    static byteLength(s, enc) { if (typeof s !== 'string') return s.byteLength; return Buffer._fromString(s, enc).length; }
    static concat(list, total) {
      if (total === undefined) total = list.reduce((a, b) => a + b.length, 0);
      const r = Buffer.alloc(total); let o = 0;
      for (const b of list) { if (o >= total) break; r.set(b.subarray(0, total - o), o); o += b.length; }
      return r;
    }
    static compare(a, b) { return a.compare(b); }
    toString(enc, start, end) {
      const s = this.subarray(start || 0, end === undefined ? this.length : end);
      enc = normEnc(enc);
      if (enc === 'utf8') return utf8dec.decode(s);
      if (enc === 'base64') return I.bytesToB64(s);
      if (enc === 'base64url') return I.bytesToB64(s).replace(/\+/g, '-').replace(/\//g, '_').replace(/=+$/, '');
      if (enc === 'hex') { let r = ''; for (const x of s) r += (x < 16 ? '0' : '') + x.toString(16); return r; }
      if (enc === 'utf16le') { let r = ''; for (let i = 0; i + 1 < s.length; i += 2) r += String.fromCharCode(s[i] | (s[i + 1] << 8)); return r; }
      let r = ''; for (let i = 0; i < s.length; i += 8192) r += String.fromCharCode.apply(null, enc === 'ascii' ? s.subarray(i, i + 8192).map((c) => c & 127) : s.subarray(i, i + 8192)); return r;
    }
    toJSON() { return { type: 'Buffer', data: Array.from(this) }; }
    equals(b) { return this.compare(b) === 0; }
    compare(b) { const n = Math.min(this.length, b.length); for (let i = 0; i < n; i++) if (this[i] !== b[i]) return this[i] < b[i] ? -1 : 1; return this.length === b.length ? 0 : this.length < b.length ? -1 : 1; }
    slice(a, b) { return this.subarray(a, b); }
    subarray(a, b) { const s = Uint8Array.prototype.subarray.call(this, a, b); return new Buffer(s.buffer, s.byteOffset, s.length); }
    write(s, offset, len, enc) { if (typeof offset === 'string') { enc = offset; offset = 0; } const b = Buffer.from(s, enc); const n = Math.min(b.length, this.length - (offset || 0), len === undefined ? Infinity : len); this.set(b.subarray(0, n), offset || 0); return n; }
    copy(t, ts, ss, se) { const s = this.subarray(ss || 0, se === undefined ? this.length : se); const n = Math.min(s.length, t.length - (ts || 0)); t.set(s.subarray(0, n), ts || 0); return n; }
    readUInt8(o) { return this[o || 0]; }
    readUInt16LE(o) { o = o || 0; return this[o] | (this[o + 1] << 8); }
    readUInt32LE(o) { o = o || 0; return (this[o] | (this[o + 1] << 8) | (this[o + 2] << 16)) + this[o + 3] * 16777216; }
    readInt32LE(o) { o = o || 0; return this[o] | (this[o + 1] << 8) | (this[o + 2] << 16) | (this[o + 3] << 24); }
    readUInt16BE(o) { o = o || 0; return (this[o] << 8) | this[o + 1]; }
    readUInt32BE(o) { o = o || 0; return this[o] * 16777216 + ((this[o + 1] << 16) | (this[o + 2] << 8) | this[o + 3]); }
    writeUInt8(v, o) { this[o || 0] = v; return (o || 0) + 1; }
    writeUInt16LE(v, o) { o = o || 0; this[o] = v; this[o + 1] = v >> 8; return o + 2; }
    writeUInt32LE(v, o) { o = o || 0; this[o] = v; this[o + 1] = v >> 8; this[o + 2] = v >> 16; this[o + 3] = v >>> 24; return o + 4; }
  }
  Buffer.poolSize = 8192;
  G.Buffer = Buffer;

  // ---------------------------------------------------------------- fs
  const fsPath = (p) => {
    if (p instanceof G.URL || (p && typeof p === 'object' && typeof p.href === 'string')) p = I.fileOf(p.href) ? I.fileOf(p.href).abs : String(p.href);
    else if (p instanceof Uint8Array) p = utf8dec.decode(p);
    p = fixSep(p);
    // Windows drive paths (a plugin building "C:/...") cannot name a game file here
    return path.resolve(p);
  };
  const encOf = (o) => (typeof o === 'string' ? o : o && o.encoding ? o.encoding : null);
  const statsOf = (s) => {
    const mt = new Date(s.mtimeMs);
    return { size: s.size, mode: s.kind === 2 ? 0o40755 : 0o100644, mtimeMs: s.mtimeMs, ctimeMs: s.mtimeMs, atimeMs: s.mtimeMs, birthtimeMs: s.mtimeMs,
      mtime: mt, ctime: mt, atime: mt, birthtime: mt, uid: 0, gid: 0, nlink: 1, dev: 0, ino: 0, blksize: 4096, blocks: Math.ceil(s.size / 512),
      isFile: () => s.kind === 1, isDirectory: () => s.kind === 2, isSymbolicLink: () => false, isFIFO: () => false, isSocket: () => false,
      isBlockDevice: () => false, isCharacterDevice: () => false };
  };
  const dataOf = (data, enc) => {
    if (typeof data === 'string') {
      const e = normEnc(enc || 'utf8');
      return e === 'utf8' ? data : Buffer.from(data, e).buffer.slice(0);
    }
    if (data instanceof ArrayBuffer) return data;
    if (ArrayBuffer.isView(data)) return data.buffer.slice(data.byteOffset, data.byteOffset + data.byteLength);
    return String(data);
  };
  const fs = {
    constants: { F_OK: 0, R_OK: 4, W_OK: 2, X_OK: 1, COPYFILE_EXCL: 1 },
    F_OK: 0, R_OK: 4, W_OK: 2, X_OK: 1,
    existsSync(p) { try { H.fsStat(fsPath(p)); return true; } catch (_) { return false; } },
    statSync(p, o) { try { return statsOf(H.fsStat(fsPath(p))); } catch (e) { if (o && o.throwIfNoEntry === false && e.code === 'ENOENT') return undefined; throw e; } },
    lstatSync(p, o) { return fs.statSync(p, o); },
    accessSync(p) { H.fsStat(fsPath(p)); },
    readFileSync(p, o) {
      const enc = encOf(o), f = fsPath(p);
      if (enc && normEnc(enc) === 'utf8') return H.fsRead(f, true);
      const ab = H.fsRead(f, false), b = new Buffer(ab, 0, ab.byteLength);
      return enc ? b.toString(enc) : b;
    },
    writeFileSync(p, data, o) { H.fsWrite(fsPath(p), dataOf(data, encOf(o)), !!(o && typeof o === 'object' && o.flag && o.flag[0] === 'a')); },
    appendFileSync(p, data, o) { H.fsWrite(fsPath(p), dataOf(data, encOf(o)), true); },
    mkdirSync(p, o) { const f = fsPath(p); H.fsMkdir(f, !!(o && typeof o === 'object' && o.recursive)); return o && o.recursive ? f : undefined; },
    readdirSync(p, o) {
      const f = fsPath(p), names = H.fsReaddir(f);
      if (o && o.withFileTypes) return names.map((name) => { const s = statsOf(H.fsStat(f + '/' + name)); return { name, isFile: s.isFile, isDirectory: s.isDirectory, isSymbolicLink: () => false }; });
      return names;
    },
    unlinkSync(p) { H.fsUnlink(fsPath(p)); },
    rmdirSync(p, o) {
      const f = fsPath(p);
      if (o && o.recursive) { fs.rmSync(f, { recursive: true }); return; }
      H.fsRmdir(f);
    },
    rmSync(p, o) {
      const f = fsPath(p);
      let s;
      try { s = H.fsStat(f); } catch (e) { if (o && o.force && e.code === 'ENOENT') return; throw e; }
      if (s.kind === 2) {
        if (!(o && o.recursive)) { const e = new Error("Path is a directory: rm returned EISDIR (is a directory) " + f); e.code = 'ERR_FS_EISDIR'; throw e; }
        for (const n of H.fsReaddir(f)) fs.rmSync(f + '/' + n, o);
        H.fsRmdir(f);
      } else H.fsUnlink(f);
    },
    renameSync(a, b) { H.fsRename(fsPath(a), fsPath(b)); },
    copyFileSync(a, b, mode) { if (mode & 1 && fs.existsSync(b)) { const e = new Error("EEXIST: file already exists, copyfile '" + a + "' -> '" + b + "'"); e.code = 'EEXIST'; throw e; } H.fsCopy(fsPath(a), fsPath(b)); },
    realpathSync(p) { return fsPath(p); },
    openSync() { throw unsupported('fs.openSync'); }, closeSync() {}, fsyncSync() {},
    watch() { return { close() {}, on() {} }; }, watchFile() {}, unwatchFile() {},
  };
  function unsupported(what) { I.logOnce(what, 'nwjs: ' + what + ' is not supported'); const e = new Error(what + ' is not supported'); e.code = 'ENOSYS'; return e; }
  fs.realpathSync.native = fs.realpathSync;
  // callback and promise forms run as tasks, like Node's thread pool completions
  const later = (fn) => (...args) => {
    const cb = typeof args[args.length - 1] === 'function' ? args.pop() : null;
    I.queueTask(() => {
      let r, err = null;
      try { r = fn(...args); } catch (e) { err = e; }
      if (cb) cb(err, r);
    });
  };
  const promised = (fn) => (...args) => new Promise((res, rej) => I.queueTask(() => { try { res(fn(...args)); } catch (e) { rej(e); } }));
  fs.promises = {};
  for (const [name, sync] of [['stat', 'statSync'], ['lstat', 'lstatSync'], ['access', 'accessSync'], ['readFile', 'readFileSync'],
    ['writeFile', 'writeFileSync'], ['appendFile', 'appendFileSync'], ['mkdir', 'mkdirSync'], ['readdir', 'readdirSync'],
    ['unlink', 'unlinkSync'], ['rmdir', 'rmdirSync'], ['rm', 'rmSync'], ['rename', 'renameSync'], ['copyFile', 'copyFileSync'], ['realpath', 'realpathSync']]) {
    fs[name] = later(fs[sync]);
    fs.promises[name] = promised(fs[sync]);
  }
  fs.exists = (p, cb) => I.queueTask(() => cb(fs.existsSync(p)));

  // ---------------------------------------------------------------- process
  const t0 = H.now();
  const process = new EventEmitter();
  const hrtime = (prev) => {
    const ms = H.now(), s = Math.floor(ms / 1000), ns = Math.floor((ms - s * 1000) * 1e6);
    if (!prev) return [s, ns];
    let ds = s - prev[0], dn = ns - prev[1];
    if (dn < 0) { ds--; dn += 1e9; }
    return [ds, dn];
  };
  hrtime.bigint = () => BigInt(Math.floor(H.now() * 1e6));
  let cwd = ROOT;
  Object.assign(process, {
    platform: 'win32', arch: 'x64', pid: 1, ppid: 0, title: 'nw', execPath: ROOT + '/Game.exe', version: 'v9.11.1',
    versions: { node: '9.11.1', nw: '0.29.4', 'node-webkit': '0.29.4', chromium: '65.0.3325.146', v8: '6.5.254.41', uv: '1.19.2', modules: '59', 'nw-flavor': 'normal' },
    release: { name: 'node' }, env: {}, argv: [ROOT + '/Game.exe'], execArgv: [], exitCode: undefined,
    mainModule: { filename: MAIN, id: '.', loaded: true, children: [], paths: [], exports: {} },
    features: {}, config: { variables: {} },
    stdout: { write(s) { H.log(String(s).replace(/\n$/, '')); return true; }, isTTY: false, on() {}, once() {} },
    stderr: { write(s) { H.log('[stderr] ' + String(s).replace(/\n$/, '')); return true; }, isTTY: false, on() {}, once() {} },
    stdin: { on() {}, once() {}, isTTY: false },
    cwd: () => cwd,
    chdir(d) { cwd = path.resolve(d); },
    exit(code) { I.log('process.exit(' + (code === undefined ? '' : code) + ')'); process.emit('exit', code || 0); H.exit(code | 0); },
    abort() { H.exit(134); },
    kill() { return false; },
    nextTick(fn, ...args) { Promise.resolve().then(() => fn(...args)); },
    hrtime,
    uptime: () => (H.now() - t0) / 1000,
    memoryUsage() { const m = H.memoryUsage(); return { rss: m.heapUsed, heapTotal: m.heapTotal, heapUsed: m.heapUsed, external: 0, arrayBuffers: 0 }; },
    cpuUsage: () => ({ user: 0, system: 0 }),
    umask: () => 0o22,
    getuid: undefined, getgid: undefined,
    emitWarning(w) { I.log('[process warning] ' + w); },
    binding() { throw unsupported('process.binding'); },
  });
  I.process = process;

  // ---------------------------------------------------------------- os, util
  const os = {
    EOL: '\r\n', platform: () => 'win32', type: () => 'Windows_NT', release: () => '10.0.19045', arch: () => 'x64', endianness: () => 'LE',
    hostname: () => 'ps4', homedir: () => ROOT, tmpdir: () => ROOT, userInfo: () => ({ username: 'player', homedir: ROOT, shell: null, uid: -1, gid: -1 }),
    cpus: () => [{ model: 'x86-64', speed: 1600, times: { user: 0, nice: 0, sys: 0, idle: 0, irq: 0 } }],
    totalmem: () => 8 * 1024 ** 3, freemem: () => 4 * 1024 ** 3, uptime: () => process.uptime(), loadavg: () => [0, 0, 0],
    networkInterfaces: () => ({}), constants: { signals: {}, errno: {} },
  };
  const inspect = (v, o) => {
    try {
      if (typeof v === 'string') return "'" + v + "'";
      if (typeof v === 'function') return '[Function: ' + (v.name || 'anonymous') + ']';
      if (v instanceof Error) return v.stack || String(v);
      return JSON.stringify(v, null, 2) ?? String(v);
    } catch (_) { return String(v); }
  };
  const util = {
    inherits(c, s) { Object.setPrototypeOf(c.prototype, s.prototype); Object.setPrototypeOf(c, s); c.super_ = s; },
    format(f, ...a) {
      if (typeof f !== 'string') return [f, ...a].map((x) => (typeof x === 'string' ? x : inspect(x))).join(' ');
      let i = 0;
      const s = f.replace(/%[sdifjoO%]/g, (m) => {
        if (m === '%%') return '%';
        if (i >= a.length) return m;
        const x = a[i++];
        return m === '%d' || m === '%i' ? String(parseInt(x, 10)) : m === '%f' ? String(parseFloat(x)) : m === '%s' ? String(x) : inspect(x);
      });
      return [s, ...a.slice(i).map((x) => (typeof x === 'string' ? x : inspect(x)))].join(' ');
    },
    inspect, isArray: Array.isArray, isDeepStrictEqual: (a, b) => JSON.stringify(a) === JSON.stringify(b),
    promisify: (fn) => (...a) => new Promise((res, rej) => fn(...a, (e, r) => (e ? rej(e) : res(r)))),
    deprecate: (fn) => fn, debuglog: () => () => {},
    types: { isPromise: (p) => p instanceof Promise, isDate: (d) => d instanceof Date, isRegExp: (r) => r instanceof RegExp },
    TextDecoder: G.TextDecoder, TextEncoder: G.TextEncoder,
  };

  // ---------------------------------------------------------------- nw
  const readManifest = () => { try { return JSON.parse(H.fsRead(ROOT + '/package.json', true)); } catch (_) { return {}; } };
  const manifest = readManifest();
  let fullscreen = false;
  const win = Object.assign(new EventEmitter(), {
    title: (manifest.window && manifest.window.title) || manifest.name || '',
    x: 0, y: 0, zoomLevel: 0, menu: null, isTransparent: false, isAlwaysOnTop: false, isKioskMode: false,
    get width() { return (manifest.window && manifest.window.width) || 816; }, set width(v) {},
    get height() { return (manifest.window && manifest.window.height) || 624; }, set height(v) {},
    get isFullscreen() { return fullscreen; },
    get window() { return G; },
    get cookies() { return { get() {}, getAll() {}, set() {}, remove() {} }; },
    showDevTools() {}, closeDevTools() {}, isDevToolsOpen: () => false,
    focus() {}, blur() {}, show() {}, hide() {}, maximize() {}, unmaximize() {}, minimize() {}, restore() {},
    enterFullscreen() { fullscreen = true; }, leaveFullscreen() { fullscreen = false; }, toggleFullscreen() { fullscreen = !fullscreen; },
    enterKioskMode() {}, leaveKioskMode() {}, toggleKioskMode() {},
    moveTo() {}, moveBy() {}, resizeTo() {}, resizeBy() {}, setPosition() {}, setResizable() {}, setAlwaysOnTop() {},
    setMinimumSize() {}, setMaximumSize() {}, setShowInTaskbar() {}, setVisibleOnAllWorkspaces() {}, requestAttention() {},
    setProgressBar() {}, setBadgeLabel() {}, capturePage(cb) { if (cb) cb(''); },
    reload() { G.location.reload(); }, reloadIgnoringCache() { G.location.reload(); }, reloadDev() { G.location.reload(); },
    // close(): 'close' listeners decide (they call close(true)); without any, quit
    close(force) {
      if (!force && win.listenerCount('close')) { win.emit('close'); return; }
      I.log('nw: window closed, quitting');
      I.quit(0);
    },
  });
  const nw = {
    Window: { get: () => win, open(u, o, cb) { I.log('nw.Window.open(' + u + ') ignored'); if (cb) cb(null); }, getAll(cb) { if (cb) cb([win]); } },
    App: Object.assign(new EventEmitter(), {
      argv: [], fullArgv: [], filteredArgv: [], manifest, dataPath: ROOT + '/save', startPath: ROOT,
      quit() { I.log('nw.App.quit()'); I.quit(0); }, closeAllWindows() { I.quit(0); }, crashBrowser() {}, crashRenderer() {},
      clearCache() {}, clearAppCache() {}, getProxyForURL: () => 'DIRECT', setProxyConfig() {}, registerGlobalHotKey() {}, unregisterGlobalHotKey() {},
      addOriginAccessWhitelistEntry() {}, removeOriginAccessWhitelistEntry() {},
    }),
    Shell: { openExternal(u) { I.log('nw.Shell.openExternal(' + u + ') ignored'); }, openItem() {}, showItemInFolder() {} },
    Screen: Object.assign(new EventEmitter(), {
      Init() {}, get screens() { return [{ id: 0, bounds: { x: 0, y: 0, width: G.screen.width, height: G.screen.height }, work_area: { x: 0, y: 0, width: G.screen.width, height: G.screen.height }, scaleFactor: 1, isBuiltIn: true, rotation: 0, touchSupport: 0 }]; },
      chooseDesktopMedia() { return false; },
    }),
    Clipboard: { get: () => ({ get: () => '', set() {}, clear() {}, readAvailableTypes: () => [] }) },
    Menu: class Menu { constructor() { this.items = []; } append(i) { this.items.push(i); } insert(i, n) { this.items.splice(n, 0, i); } remove() {} removeAt() {} popup() {} createMacBuiltin() {} },
    MenuItem: class MenuItem { constructor(o) { Object.assign(this, o); } },
    Shortcut: class Shortcut { constructor(o) { Object.assign(this, o); } },
    Tray: class Tray { constructor(o) { Object.assign(this, o); } remove() {} },
    global: null,
    process,
    require: null,
  };
  G.nw = nw;

  // ---------------------------------------------------------------- require
  const builtins = { fs, path, os, events: EventEmitter, util, buffer: { Buffer }, process, 'nw.gui': nw, 'fs/promises': fs.promises,
    url: { URL: G.URL, URLSearchParams: G.URLSearchParams, fileURLToPath: (u) => I.fileOf(String(u.href || u)).abs, pathToFileURL: (p) => new G.URL('file://' + p) },
    string_decoder: { StringDecoder: class StringDecoder { constructor(e) { this.e = e; } write(b) { return Buffer.from(b).toString(this.e); } end(b) { return b ? this.write(b) : ''; } } },
    timers: { setTimeout: G.setTimeout, clearTimeout: G.clearTimeout, setInterval: G.setInterval, clearInterval: G.clearInterval, setImmediate: G.setImmediate, clearImmediate: G.clearImmediate },
    assert: Object.assign((v, m) => { if (!v) throw new Error(m || 'Assertion failed'); }, { ok: (v, m) => { if (!v) throw new Error(m || 'Assertion failed'); }, equal: (a, b, m) => { if (a != b) throw new Error(m || a + ' == ' + b); } }) };
  const moduleCache = new Map();
  function makeRequire(fromDir) {
    const req = function require(name) {
      name = String(name).replace(/^node:/, '');
      if (Object.prototype.hasOwnProperty.call(builtins, name)) return builtins[name];
      if (/^(\.{1,2}\/|\/)/.test(name)) return loadFile(path.resolve(fromDir, name));
      I.logOnce('require:' + name, "nwjs: require('" + name + "'): no such module here");
      const e = new Error("Cannot find module '" + name + "'");
      e.code = 'MODULE_NOT_FOUND';
      throw e;
    };
    req.resolve = (n) => (/^(\.{1,2}\/|\/)/.test(n) ? path.resolve(fromDir, n) : n);
    req.cache = {};
    req.main = process.mainModule;
    return req;
  }
  // local CommonJS modules (a few plugins ship helpers as node modules)
  function loadFile(f) {
    const tries = [f, f + '.js', f + '.json', f + '/index.js'];
    for (const t of tries) {
      if (moduleCache.has(t)) return moduleCache.get(t).exports;
      let src;
      try { if (H.fsStat(t).kind !== 1) continue; src = H.fsRead(t, true); } catch (_) { continue; }
      const module = { exports: {}, filename: t, id: t, loaded: false, children: [], paths: [] };
      moduleCache.set(t, module);
      if (t.endsWith('.json')) { module.exports = JSON.parse(src); return module.exports; }
      const fn = (0, eval)('(function (exports, require, module, __filename, __dirname) {' + src + '\n})');
      fn.call(module.exports, module.exports, makeRequire(path.dirname(t)), module, t, path.dirname(t));
      module.loaded = true;
      return module.exports;
    }
    const e = new Error("Cannot find module '" + f + "'");
    e.code = 'MODULE_NOT_FOUND';
    throw e;
  }
  const require = makeRequire(INDEX_DIR);
  nw.require = require;

  // Node's global object: NW.js keeps it apart from window, with Node's names on it
  const nodeGlobal = {
    process, Buffer, require, console: G.console, setTimeout: G.setTimeout, clearTimeout: G.clearTimeout, setInterval: G.setInterval,
    clearInterval: G.clearInterval, setImmediate: G.setImmediate, clearImmediate: G.clearImmediate, window: G, nw,
  };
  nodeGlobal.global = nodeGlobal; nodeGlobal.GLOBAL = nodeGlobal; nodeGlobal.root = nodeGlobal;
  nw.global = nodeGlobal;
  G.global = nodeGlobal;
  G.process = process;
  G.require = require;
  G.__filename = MAIN; G.__dirname = INDEX_DIR;

  // quitting: 'exit' listeners, localStorage written, then the runtime stops after this frame
  let quitting = false;
  I.quit = (code) => {
    if (quitting) return;
    quitting = true;
    try { process.emit('exit', code); } catch (e) { I.reportError(e); }
    try { I.dispatch(G, new G.Event('beforeunload')); I.dispatch(G, new G.Event('unload')); } catch (e) { I.reportError(e); }
    I.flushStorage();
    H.exit(code);
  };
})();
