// Prelude 10/11: the NW.js / Node.js side MV and MZ see (DESIGN 5.8): require('fs' | 'path' | 'os'
// | 'events' | 'util' | 'nw.gui'), process, Buffer, nw, global. Files go through the native fs
// (src/nwjs/fs.c), confined to the game folder. Platform: win32, since games and plugins are
// made and tested on Windows.
(() => {
  'use strict';
  const I = globalThis.__mvmzI, G = I.G, H = I.H;
  const INDEX_DIR = H.gameDir;                                          // index.html's folder
  const ROOT = /\/www$/.test(INDEX_DIR) ? INDEX_DIR.slice(0, -4) : INDEX_DIR;   // package.json's folder
  const USER_FS = H.userDir || ROOT;   // the user folder on disk (drive C: of the Windows paths below)
  const MAIN = INDEX_DIR + '/index.html';

  // ---------------------------------------------------------------- events
  // a plain constructor, as Node's: old modules call EventEmitter.call(this) and set __proto__
  function EventEmitter() { EventEmitter.init.call(this); }
  EventEmitter.init = function () { if (!Object.prototype.hasOwnProperty.call(this, '_ev')) Object.defineProperty(this, '_ev', { value: new Map(), writable: true, configurable: true }); if (this._max === undefined) this._max = 10; };
  Object.assign(EventEmitter.prototype, {
    _list(n) { if (!Object.prototype.hasOwnProperty.call(this, '_ev')) EventEmitter.init.call(this); let l = this._ev.get(n); if (!l) this._ev.set(n, l = []); return l; },
    on(n, fn) { this._list(n).push({ fn, once: false }); return this; },
    addListener(n, fn) { return this.on(n, fn); },
    prependListener(n, fn) { this._list(n).unshift({ fn, once: false }); return this; },
    prependOnceListener(n, fn) { this._list(n).unshift({ fn, once: true }); return this; },
    once(n, fn) { this._list(n).push({ fn, once: true }); return this; },
    off(n, fn) { const l = this._list(n), i = l.findIndex((e) => e.fn === fn); if (i >= 0) l.splice(i, 1); return this; },
    removeListener(n, fn) { return this.off(n, fn); },
    removeAllListeners(n) { this._list('');  if (n === undefined) this._ev.clear(); else this._ev.delete(n); return this; },
    emit(n, ...args) {
      const l = Object.prototype.hasOwnProperty.call(this, '_ev') && this._ev.get(n);
      if (!l || !l.length) { if (n === 'error') throw args[0] instanceof Error ? args[0] : new Error('Unhandled error. (' + args[0] + ')'); return false; }
      for (const e of l.slice()) { if (e.once) this.off(n, e.fn); e.fn.apply(this, args); }
      return true;
    },
    listeners(n) { return this._list(n).map((e) => e.fn); },
    rawListeners(n) { return this.listeners(n); },
    listenerCount(n) { return this._list(n).length; },
    eventNames() { this._list(''); return [...this._ev.keys()].filter((k) => this._ev.get(k).length); },
    setMaxListeners(n) { this._max = n; return this; },
    getMaxListeners() { return this._max === undefined ? EventEmitter.defaultMaxListeners : this._max; },
  });
  for (const k of Object.keys(EventEmitter.prototype)) Object.defineProperty(EventEmitter.prototype, k, { enumerable: false });
  EventEmitter.EventEmitter = EventEmitter;
  EventEmitter.defaultMaxListeners = 10;

  // ---------------------------------------------------------------- path (posix; '\' read as '/')
  // Windows drive paths ("C:/...", see windowsEnv) are absolute too, with "C:/" as their root, so
  // that path.resolve(os.homedir(), ...) stays on drive C: as on Windows. Separators stay '/'.
  const fixSep = (p) => String(p).replace(/\\/g, '/');
  // [root, rest]: root is 'C:/' (any drive; "C:" alone counts as its root), '/' or ''
  const splitRoot = (p) => {
    const m = /^([a-zA-Z]:)(\/+|$)/.exec(p);
    if (m) return [m[1] + '/', p.slice(m[0].length)];
    return p[0] === '/' ? ['/', p.slice(1)] : ['', p];
  };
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
      const [root, rest] = splitRoot(p), trail = rest !== '' && p.endsWith('/');
      let r = normalizeArray(rest.split('/'), !!root).join('/');
      if (!r && !root) r = '.';
      if (r && trail) r += '/';
      return root + r;
    },
    join(...a) { const j = a.map(fixSep).filter((x) => x !== '').join('/'); return j ? path.normalize(j) : '.'; },
    resolve(...a) {
      let r = '';
      for (let i = a.length - 1; i >= 0 && !splitRoot(r)[0]; i--) { const p = fixSep(a[i]); if (p) r = p + (r ? '/' + r : ''); }
      if (!splitRoot(r)[0]) r = process.cwd() + (r ? '/' + r : '');
      const [root, rest] = splitRoot(r);
      return root + normalizeArray(rest.split('/'), true).join('/');
    },
    isAbsolute(p) { return !!splitRoot(fixSep(p))[0]; },
    dirname(p) {
      p = fixSep(p);
      if (!p) return '.';
      const [root, rest] = splitRoot(p), e = rest.replace(/\/+$/, '');
      const i = e.lastIndexOf('/');
      return i < 0 ? root || '.' : root + e.slice(0, i);
    },
    basename(p, ext) { const b = fixSep(p).replace(/\/+$/, '').split('/').pop() || ''; return ext && b.endsWith(ext) && b !== ext ? b.slice(0, -ext.length) : b; },
    extname(p) { const b = path.basename(p), i = b.lastIndexOf('.'); return i <= 0 ? '' : b.slice(i); },
    relative(from, to) {
      const [fr, fp] = splitRoot(path.resolve(from)), [tr, tp] = splitRoot(path.resolve(to));
      if (fr.toLowerCase() !== tr.toLowerCase()) return tr + tp;   // another drive: Node gives the target
      const f = fp.split('/').filter(Boolean), t = tp.split('/').filter(Boolean);
      const same = fr === '/' ? (x, y) => x === y : (x, y) => x.toLowerCase() === y.toLowerCase();   // Windows: any case
      let i = 0;
      while (i < f.length && i < t.length && same(f[i], t[i])) i++;
      return f.slice(i).map(() => '..').concat(t.slice(i)).join('/');
    },
    parse(p) {
      p = fixSep(p);
      const root = splitRoot(p)[0], base = path.basename(p), ext = path.extname(p);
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
    if (typeof p === 'string' && p.includes('\0')) {   // as Node: never cut short at the NUL
      const e = new TypeError("The argument 'path' must be a string, Uint8Array, or URL without null bytes. Received " + JSON.stringify(p));
      e.code = 'ERR_INVALID_ARG_VALUE';
      throw e;
    }
    // Resolved first (a relative path after process.chdir to a drive path is on that drive).
    // Windows drive paths: C:\ is the game's user folder (the stand-in profile, see windowsEnv);
    // other drives are folders inside it. Their ".." stop at the drive's root (path.resolve), so a
    // drive path never leaves the user folder. Game files keep their real paths.
    p = path.resolve(p);
    const [root, rest] = splitRoot(p);
    if (root.length === 3) return USER_FS + (root[0].toUpperCase() === 'C' ? '' : '/drive-' + root[0].toLowerCase()) + (rest ? '/' + rest : '');
    return p;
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
  // The game's stand-in for a Windows user profile. Games written for Windows build paths from these
  // variables with drive letters (some rebuild them part by part, which only works from "C:"), so
  // they are Windows paths on drive C:, and fsPath maps C:\ to the user folder on disk
  // (MvmzRuntimeConfig.user_dir in src/js/runtime.h). Windows reads environment names without
  // regard to case, so the object does too.
  const USER = 'C:\\Users\\player', TEMP_DIR = USER + '\\AppData\\Local\\Temp';
  function windowsEnv() {
    const e = {
      APPDATA: USER + '\\AppData\\Roaming', LOCALAPPDATA: USER + '\\AppData\\Local', USERPROFILE: USER,
      HOMEDRIVE: 'C:', HOMEPATH: '\\Users\\player', TEMP: TEMP_DIR, TMP: TEMP_DIR,
      USERNAME: 'player', COMPUTERNAME: 'PS4', USERDOMAIN: 'PS4', OS: 'Windows_NT', PROCESSOR_ARCHITECTURE: 'AMD64',
      NUMBER_OF_PROCESSORS: '8', PUBLIC: 'C:\\Users\\Public', ProgramData: 'C:\\ProgramData', ALLUSERSPROFILE: 'C:\\ProgramData',
      PATH: 'C:\\Windows\\system32;C:\\Windows', PATHEXT: '.COM;.EXE;.BAT;.CMD', SystemDrive: 'C:', SystemRoot: 'C:\\Windows',
      windir: 'C:\\Windows', ComSpec: 'C:\\Windows\\system32\\cmd.exe',
    };
    const key = (t, k) => (typeof k === 'string' && !(k in t) ? Object.keys(t).find((n) => n.toLowerCase() === k.toLowerCase()) || k : k);
    return new Proxy(e, {
      get: (t, k) => t[key(t, k)], has: (t, k) => key(t, k) in t,
      set: (t, k, v) => { t[key(t, k)] = String(v); return true; }, deleteProperty: (t, k) => delete t[key(t, k)],
    });
  }
  Object.assign(process, {
    platform: 'win32', arch: 'x64', pid: 1, ppid: 0, title: 'nw', execPath: ROOT + '/Game.exe', version: 'v9.11.1',
    versions: { node: '9.11.1', nw: '0.29.4', 'node-webkit': '0.29.4', chromium: '65.0.3325.146', v8: '6.5.254.41', uv: '1.19.2', modules: '59', 'nw-flavor': 'normal' },
    release: { name: 'node' }, env: windowsEnv(), argv: [ROOT + '/Game.exe'], execArgv: [], exitCode: undefined,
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
    hostname: () => 'PS4', homedir: () => USER, tmpdir: () => TEMP_DIR, userInfo: () => ({ username: 'player', homedir: USER, shell: null, uid: -1, gid: -1 }),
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

  // ---------------------------------------------------------------- zlib
  // Sync and callback forms of the one-shot functions (native coder: src/nwjs/zlib.c). Streams
  // (createInflate and the rest) are not here yet. Input: Buffer, typed array, DataView,
  // ArrayBuffer or string (UTF-8); output: Buffer.
  const zlib = (() => {
    const bytes = (v) => {
      if (typeof v === 'string') v = Buffer.from(v);
      if (v instanceof ArrayBuffer) return [v, 0, v.byteLength];
      if (ArrayBuffer.isView(v)) return [v.buffer, v.byteOffset, v.byteLength];
      throw new TypeError('The "buffer" argument must be of type string or an instance of Buffer, TypedArray, DataView, or ArrayBuffer.');
    };
    const buf = (ab) => new Buffer(ab, 0, ab.byteLength);
    const level = (o) => (o && typeof o.level === 'number' ? o.level : -1);
    const inflate = (fmt) => (v) => buf(H.zlibInflate(...bytes(v), fmt));
    const deflate = (fmt) => (v, o) => buf(H.zlibDeflate(...bytes(v), fmt, level(o)));
    const z = {
      inflateSync: inflate(0), inflateRawSync: inflate(1), gunzipSync: inflate(2), unzipSync: inflate(3),
      deflateSync: deflate(0), deflateRawSync: deflate(1), gzipSync: deflate(2),
      crc32: (v, c) => H.zlibCrc32(...bytes(v), c >>> 0),
      constants: { Z_NO_FLUSH: 0, Z_PARTIAL_FLUSH: 1, Z_SYNC_FLUSH: 2, Z_FULL_FLUSH: 3, Z_FINISH: 4, Z_OK: 0, Z_STREAM_END: 1,
        Z_NEED_DICT: 2, Z_ERRNO: -1, Z_STREAM_ERROR: -2, Z_DATA_ERROR: -3, Z_MEM_ERROR: -4, Z_BUF_ERROR: -5,
        Z_NO_COMPRESSION: 0, Z_BEST_SPEED: 1, Z_BEST_COMPRESSION: 9, Z_DEFAULT_COMPRESSION: -1, Z_DEFAULT_STRATEGY: 0 },
    };
    // callback forms (fn(buf, [opts], cb)): the result arrives on a later task, as in Node
    for (const n of ['inflate', 'inflateRaw', 'gunzip', 'unzip', 'deflate', 'deflateRaw', 'gzip']) {
      const sync = z[n + 'Sync'];
      z[n] = (v, o, cb) => {
        if (typeof o === 'function') { cb = o; o = undefined; }
        let r, e = null;
        try { r = sync(v, o); } catch (err) { e = err; }
        G.setTimeout(() => cb(e, r), 0);
      };
    }
    Object.assign(z, z.constants);
    return z;
  })();

  // ---------------------------------------------------------------- crypto
  // Hashes (native, src/nwjs/hash.c), HMAC, PBKDF2 and random bytes. Ciphers are not here yet.
  const crypto = (() => {
    const bytesOf = (v, enc) => {
      if (typeof v === 'string') return Buffer.from(v, enc || 'utf8');
      if (ArrayBuffer.isView(v)) return new Uint8Array(v.buffer, v.byteOffset, v.byteLength);
      if (v instanceof ArrayBuffer) return new Uint8Array(v);
      throw new TypeError('The "data" argument must be of type string or an instance of Buffer, TypedArray, or DataView.');
    };
    const algOf = (a) => String(a).toLowerCase().replace(/^rsa-/, '');
    const raw = (alg, u8) => new Buffer(H.hashDigest(alg, u8.buffer, u8.byteOffset, u8.byteLength));
    const out = (b, enc) => (enc && enc !== 'buffer' ? b.toString(enc) : b);
    const blockOf = (alg) => (alg === 'sha384' || alg === 'sha512' || alg === 'sha-512' ? 128 : 64);
    class Hash {
      constructor(alg, parts) { this._alg = algOf(alg); raw(this._alg, new Uint8Array(0)); this._parts = parts || []; this._done = false; }
      update(v, enc) {
        if (this._done) { const e = new Error('Digest already called'); e.code = 'ERR_CRYPTO_HASH_FINALIZED'; throw e; }
        this._parts.push(Buffer.from(bytesOf(v, enc))); return this;
      }
      digest(enc) { this._done = true; return out(raw(this._alg, Buffer.concat(this._parts)), enc); }
      copy() { return new Hash(this._alg, this._parts.slice()); }
    }
    const hmacRaw = (alg, key, msg) => {
      const bs = blockOf(alg);
      let k = Buffer.from(bytesOf(key));
      if (k.length > bs) k = raw(alg, k);
      const ipad = Buffer.alloc(bs, 0x36), opad = Buffer.alloc(bs, 0x5c);
      for (let i = 0; i < k.length; i++) { ipad[i] ^= k[i]; opad[i] ^= k[i]; }
      return raw(alg, Buffer.concat([opad, raw(alg, Buffer.concat([ipad, msg]))]));
    };
    class Hmac {
      constructor(alg, key) { this._alg = algOf(alg); raw(this._alg, new Uint8Array(0)); this._key = key; this._parts = []; }
      update(v, enc) { this._parts.push(Buffer.from(bytesOf(v, enc))); return this; }
      digest(enc) { return out(hmacRaw(this._alg, this._key, Buffer.concat(this._parts)), enc); }
    }
    const pbkdf2Sync = (pw, salt, iter, len, alg) => {
      alg = algOf(alg || 'sha1'); pw = Buffer.from(bytesOf(pw)); salt = Buffer.from(bytesOf(salt));
      const r = Buffer.alloc(len);
      for (let blk = 1, off = 0; off < len; blk++) {
        const ib = Buffer.from([blk >>> 24, (blk >>> 16) & 255, (blk >>> 8) & 255, blk & 255]);
        let u = hmacRaw(alg, pw, Buffer.concat([salt, ib])); const t = Buffer.from(u);
        for (let i = 1; i < iter; i++) { u = hmacRaw(alg, pw, u); for (let j = 0; j < t.length; j++) t[j] ^= u[j]; }
        r.set(t.subarray(0, Math.min(t.length, len - off)), off); off += t.length;
      }
      return r;
    };
    const randomBytes = (n, cb) => {
      const b = Buffer.alloc(n);
      for (let i = 0; i < n; i += 65536) G.crypto.getRandomValues(b.subarray(i, Math.min(n, i + 65536)));
      if (typeof cb === 'function') { G.setTimeout(() => cb(null, b), 0); return undefined; }
      return b;
    };
    const no = (what) => () => { throw unsupported('crypto.' + what); };
    return {
      createHash: (a) => new Hash(a), createHmac: (a, k) => new Hmac(a, k), Hash, Hmac,
      getHashes: () => ['md5', 'sha1', 'sha224', 'sha256', 'sha384', 'sha512'],
      getCiphers: () => [],
      pbkdf2Sync,
      pbkdf2: (pw, salt, iter, len, alg, cb) => { let r, e = null; try { r = pbkdf2Sync(pw, salt, iter, len, alg); } catch (err) { e = err; } G.setTimeout(() => cb(e, r), 0); },
      randomBytes, pseudoRandomBytes: randomBytes,
      randomFillSync: (b) => { G.crypto.getRandomValues(new Uint8Array(b.buffer, b.byteOffset, b.byteLength)); return b; },
      randomInt: (a, b) => { if (b === undefined) { b = a; a = 0; } return a + Math.floor(Math.random() * (b - a)); },
      randomUUID: () => G.crypto.randomUUID(),
      getRandomValues: (a) => G.crypto.getRandomValues(a),
      timingSafeEqual: (a, b) => { if (a.length !== b.length) throw new RangeError('Input buffers must have the same byte length'); let d = 0; for (let i = 0; i < a.length; i++) d |= a[i] ^ b[i]; return d === 0; },
      createCipheriv: no('createCipheriv'), createDecipheriv: no('createDecipheriv'), createCipher: no('createCipher'), createDecipher: no('createDecipher'),
      scryptSync: no('scryptSync'), generateKeyPairSync: no('generateKeyPairSync'), createSign: no('createSign'), createVerify: no('createVerify'),
      publicEncrypt: no('publicEncrypt'), privateDecrypt: no('privateDecrypt'),
      constants: {}, webcrypto: G.crypto,
    };
  })();

  // ---------------------------------------------------------------- Steam (greenworks)
  // Native Node addons (.node files) cannot load here. Greenworks' addon (the Steamworks binding
  // many commercial games ship) gets a stand-in that reports Steam as not running, the same
  // answer the real one gives on a PC without Steam: the game's own fallback runs, nothing
  // pretends to be Steam. Calls the stand-in does not know return undefined (logged once each).
  const GREENWORKS_ADDON = /^greenworks-(win|osx|linux)(32|64)(\.node)?$/i;
  function steamStandIn() {
    I.logOnce('greenworks', 'nwjs: greenworks (Steam) addon: stand-in loaded, Steam reported as not running');
    const notRunning = () => new Error('Steam is not running');
    const fail = (name) => (...a) => { const err = a.reverse().find((f) => typeof f === 'function'); if (err) G.setTimeout(() => err(notRunning()), 0); };
    const t = {
      _version: '0.0.0-mvmz', _steam_events: {}, Utils: {}, FileShare: {}, UGCMatchingType: {}, UGCQueryType: {}, UserUGCList: {}, UserUGCListSortOrder: {}, UGCItemState: {},
      initAPI: () => false, isSteamRunning: () => false, restartAppIfNecessary: () => false,
      getAppId: () => 0, getAppBuildId: () => 0,
      getSteamId: () => ({ flags: {}, type: {}, accountId: 0, staticAccountId: '0', steamId: '0', isValid: 0, level: 0, screenName: 'Player' }),
      getCurrentGameLanguage: () => 'english', getCurrentUILanguage: () => 'english', getCurrentGameInstallDir: () => INDEX_DIR,
      getAchievementNames: () => [], getNumberOfAchievements: () => 0, getNumberOfPlayers: fail('getNumberOfPlayers'),
      activateAchievement: fail('activateAchievement'), getAchievement: fail('getAchievement'), clearAchievement: fail('clearAchievement'),
      indicateAchievementProgress: () => false, storeStats: fail('storeStats'), getStatInt: () => 0, getStatFloat: () => 0, setStat: () => false,
      isCloudEnabled: () => false, isCloudEnabledForUser: () => false, enableCloud: () => false, getCloudQuota: fail('getCloudQuota'),
      saveTextToFile: fail('saveTextToFile'), readTextFromFile: fail('readTextFromFile'), saveFilesToCloud: fail('saveFilesToCloud'),
      isSubscribedApp: () => false, isAppInstalled: () => false, isDLCInstalled: () => false, getDLCCount: () => 0,
      activateGameOverlay: () => {}, activateGameOverlayToWebPage: () => {}, isGameOverlayEnabled: () => false,
      getFriendCount: () => 0, getFriends: () => [], runCallbacks: () => {},
    };
    return new Proxy(t, {
      get(o, k, r) {
        if (k in o || typeof k === 'symbol' || !/^[a-z][A-Za-z0-9]*$/.test(k) || k === 'then' || k === 'toJSON' || k === 'inspect') return Reflect.get(o, k, r);
        I.logOnce('greenworks.' + k, 'nwjs: greenworks.' + k + ': Steam is not running here');
        return () => undefined;
      },
    });
  }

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
  const builtins = { fs, path, os, events: EventEmitter, util, zlib, crypto, buffer: { Buffer }, process, 'nw.gui': nw, 'fs/promises': fs.promises,
    url: { URL: G.URL, URLSearchParams: G.URLSearchParams, fileURLToPath: (u) => I.fileOf(String(u.href || u)).abs, pathToFileURL: (p) => new G.URL('file://' + p) },
    string_decoder: { StringDecoder: class StringDecoder { constructor(e) { this.e = e; } write(b) { return Buffer.from(b).toString(this.e); } end(b) { return b ? this.write(b) : ''; } } },
    timers: { setTimeout: G.setTimeout, clearTimeout: G.clearTimeout, setInterval: G.setInterval, clearInterval: G.clearInterval, setImmediate: G.setImmediate, clearImmediate: G.clearImmediate },
    assert: Object.assign((v, m) => { if (!v) throw new Error(m || 'Assertion failed'); }, { ok: (v, m) => { if (!v) throw new Error(m || 'Assertion failed'); }, equal: (a, b, m) => { if (a != b) throw new Error(m || a + ' == ' + b); } }) };
  // Modules implemented in part. Code that feature-detects them (try { require('crypto') } catch
  // { pure-JS fallback }) must still get its fallback when it needs a missing part, so require
  // throws MODULE_NOT_FOUND, as before these modules existed, for a calling script whose source
  // names one of the missing members. Scripts whose names are hidden (encoded strings) get the
  // module; the missing members throw ENOSYS when called.
  const PARTIAL = {
    crypto: /\b(createCipheriv|createDecipheriv|createCipher|createDecipher|scrypt(Sync)?|generateKeyPair(Sync)?|createSign|createVerify|publicEncrypt|privateDecrypt|privateEncrypt|publicDecrypt|createECDH|createDiffieHellman|getDiffieHellman|hkdf(Sync)?|createSecretKey|createPublicKey|createPrivateKey)\b/,
    zlib: /\b(create(Gunzip|Gzip|Inflate|Deflate|InflateRaw|DeflateRaw|Unzip|BrotliCompress|BrotliDecompress)|brotli(Compress|Decompress)(Sync)?)\b/,
  };
  const needsCache = new Map();   // file -> source text, or '' when it cannot be read
  const sourceOf = (file) => {
    let src = needsCache.get(file);
    if (src === undefined) {
      try { src = H.fsRead(file[0] === '/' ? file : INDEX_DIR + '/' + file, true); } catch (_) { src = ''; }
      needsCache.set(file, src);
    }
    return src;
  };
  // the script that called require: the first stack frame outside the prelude and eval'd code
  const callerFile = () => {
    for (const line of String(new Error().stack).split('\n')) {
      // QuickJS / V8: "at fn (file:1:2)"; JSC: "fn@file:1:2" or "file:1:2"
      const m = /\((.*):\d+:\d+\)$/.exec(line) || /^(?:[^@]*@)?([^\s@][^@]*):\d+:\d+$/.exec(line);
      if (m && !m[1].startsWith('src/') && m[1] !== '<input>') return m[1];
    }
    return null;
  };
  function partialRefused(name, fromFile) {
    const re = PARTIAL[name];
    if (!re) return false;
    const file = fromFile || callerFile();
    const m = file ? re.exec(sourceOf(file)) : null;
    if (!m) return false;
    I.logOnce('require-partial:' + name + ':' + file, "nwjs: require('" + name + "') from " + file + ': not found (it uses ' + m[0] + ', which is not supported), so its fallback runs');
    return true;
  }
  const moduleCache = new Map();
  function makeRequire(fromDir, fromFile) {
    const req = function require(name) {
      name = String(name).replace(/^node:/, '');
      const builtin = Object.prototype.hasOwnProperty.call(builtins, name);
      if (builtin && !partialRefused(name, fromFile)) return builtins[name];
      if (!builtin && /^(\.{1,2}\/|\/)/.test(name)) return loadFile(path.resolve(fromDir, name));
      if (!builtin) I.logOnce('require:' + name, "nwjs: require('" + name + "'): no such module here");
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
    const tries = [f, f + '.js', f + '.json', f + '.node', f + '/index.js'];
    for (const t of tries) {
      if (moduleCache.has(t)) return moduleCache.get(t).exports;
      let src;
      try { if (H.fsStat(t).kind !== 1) continue; } catch (_) { continue; }
      if (t.endsWith('.node')) return nativeAddon(t);
      try { src = H.fsRead(t, true); } catch (_) { continue; }
      const module = { exports: {}, filename: t, id: t, loaded: false, children: [], paths: [] };
      moduleCache.set(t, module);
      if (t.endsWith('.json')) { module.exports = JSON.parse(src); return module.exports; }
      const fn = (0, eval)('(function (exports, require, module, __filename, __dirname) {' + src + '\n})');
      fn.call(module.exports, module.exports, makeRequire(path.dirname(t), t), module, t, path.dirname(t));
      module.loaded = true;
      return module.exports;
    }
    // greenworks.js picks its addon by platform and arch; the stand-in answers whichever it asks for
    if (GREENWORKS_ADDON.test(path.basename(f))) return nativeAddon(f.replace(/(\.node)?$/, '.node'));
    const e = new Error("Cannot find module '" + f + "'");
    e.code = 'MODULE_NOT_FOUND';
    throw e;
  }
  function nativeAddon(t) {
    if (moduleCache.has(t)) return moduleCache.get(t).exports;
    if (GREENWORKS_ADDON.test(path.basename(t))) {
      const module = { exports: steamStandIn(), filename: t, id: t, loaded: true, children: [], paths: [] };
      moduleCache.set(t, module);
      return module.exports;
    }
    I.logOnce('addon:' + t, 'nwjs: native addon ' + t + ' cannot load here');
    const e = new Error(t + ': native Node addons cannot load on this system');
    e.code = 'ERR_DLOPEN_FAILED';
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
