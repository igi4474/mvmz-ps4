// Fake NW.js environment (Linux-like) so MV/MZ take their desktop code path, exactly what our
// PS4 runtime will do. Every member read / call on require()'d modules, process, nw, global and
// Buffer is recorded as "node:..." keys. Missing members are recorded with "(MISSING)".
// File access goes through synchronous XHR to the driver's /__fs endpoint: reads come from the
// game folder (or the write overlay), writes only ever land in the driver's overlay folder.
(() => {
  'use strict';
  const G = globalThis, T = G.__trace, CFG = G.__TRACE_CFG || {};
  if (!T || !CFG.nwjs || G.require) return;
  const O = Object, R = Reflect;
  const XHR = XMLHttpRequest; // wrapped by the tracer, but all calls below run inside T.quiet()
  const ROOT = '/game';
  const MAIN = ROOT + '/' + (CFG.webRoot ? CFG.webRoot + '/' : '') + 'index.html';
  const t = T.types;

  // ------------------------------------------------------------ path (posix)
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
    normalize(p) { const abs = p.startsWith('/'); const trail = p.endsWith('/'); let r = normalizeArray(p.split('/'), abs).join('/'); if (!r && !abs) r = '.'; if (r && trail) r += '/'; return (abs ? '/' : '') + r; },
    join(...a) { const j = a.filter((x) => x !== '').join('/'); return j ? path.normalize(j) : '.'; },
    resolve(...a) { let r = ''; for (let i = a.length - 1; i >= 0 && !r.startsWith('/'); i--) if (a[i]) r = a[i] + (r ? '/' + r : ''); if (!r.startsWith('/')) r = ROOT + (r ? '/' + r : ''); const n = path.normalize(r); return n.length > 1 && n.endsWith('/') ? n.slice(0, -1) : n; },
    isAbsolute(p) { return p.startsWith('/'); },
    dirname(p) { if (!p) return '.'; const s = p.replace(/\/+$/, ''); const i = s.lastIndexOf('/'); return i < 0 ? '.' : i === 0 ? '/' : s.slice(0, i); },
    basename(p, ext) { let b = p.replace(/\/+$/, ''); b = b.slice(b.lastIndexOf('/') + 1); if (ext && b.endsWith(ext) && b !== ext) b = b.slice(0, -ext.length); return b; },
    extname(p) { const b = path.basename(p); const i = b.lastIndexOf('.'); return i <= 0 ? '' : b.slice(i); },
    relative(from, to) { const f = path.resolve(from).split('/').filter(Boolean), tt = path.resolve(to).split('/').filter(Boolean); let i = 0; while (i < f.length && i < tt.length && f[i] === tt[i]) i++; return [...Array(f.length - i).fill('..'), ...tt.slice(i)].join('/'); },
    parse(p) { const root = p.startsWith('/') ? '/' : ''; const base = path.basename(p); const ext = path.extname(p); return { root, dir: path.dirname(p), base, ext, name: ext ? base.slice(0, -ext.length) : base }; },
    format(o) { return (o.dir ? o.dir + '/' : o.root || '') + (o.base || (o.name || '') + (o.ext || '')); },
    toNamespacedPath(p) { return p; },
  };
  path.posix = path;
  path.win32 = path; // NW.js on Windows would differ; we emulate Linux NW.js

  // ------------------------------------------------------------ Buffer (minimal)
  class Buffer extends Uint8Array {
    static from(v, enc) { return T.quiet(() => Buffer._from(v, enc)); }
    static _from(v, enc) {
      if (typeof v === 'string') {
        if (enc === 'base64') { const b = atob(v); const u = new Buffer(b.length); for (let i = 0; i < b.length; i++) u[i] = b.charCodeAt(i); return u; }
        if (enc === 'binary' || enc === 'latin1') { const u = new Buffer(v.length); for (let i = 0; i < v.length; i++) u[i] = v.charCodeAt(i) & 255; return u; }
        const e = new TextEncoder().encode(v); const u = new Buffer(e.length); u.set(e); return u;
      }
      if (v instanceof ArrayBuffer) return new Buffer(v);
      const u = new Buffer(v.length); u.set(v); return u;
    }
    static alloc(n) { return new Buffer(n); }
    static isBuffer(v) { return v instanceof Buffer; }
    static byteLength(s) { return new TextEncoder().encode(String(s)).length; }
    static concat(list) { let n = 0; for (const b of list) n += b.length; const u = new Buffer(n); let o = 0; for (const b of list) { u.set(b, o); o += b.length; } return u; }
    toString(enc) { return T.quiet(() => this._toString(enc)); }
    _toString(enc) {
      if (enc === 'base64') { let s = ''; for (let i = 0; i < this.length; i++) s += String.fromCharCode(this[i]); return btoa(s); }
      if (enc === 'binary' || enc === 'latin1') { let s = ''; for (let i = 0; i < this.length; i++) s += String.fromCharCode(this[i]); return s; }
      return new TextDecoder().decode(this);
    }
  }

  // ------------------------------------------------------------ fs over sync XHR
  function fsCall(op, p, extra) {
    return T.quiet(() => {
      const x = new XHR();
      x.open('POST', '/__fs', false);
      x.setRequestHeader('Content-Type', 'application/json');
      x.send(JSON.stringify(Object.assign({ op, path: p }, extra || {})));
      const r = JSON.parse(x.responseText);
      if (r.err) { const e = new Error(r.err + ': ' + op + " '" + p + "'"); e.code = r.err; throw e; }
      return r;
    });
  }
  const abs = (p) => path.resolve(String(p));
  function decodeData(r, opts) {
    const enc = typeof opts === 'string' ? opts : opts && opts.encoding;
    const bin = atob(r.b64);
    if (enc === 'binary' || enc === 'latin1') return bin;
    const u = new Buffer(bin.length); for (let i = 0; i < bin.length; i++) u[i] = bin.charCodeAt(i);
    return enc ? u.toString(enc) : u;
  }
  function encodeData(d, opts) {
    const enc = typeof opts === 'string' ? opts : opts && opts.encoding;
    let u;
    if (typeof d === 'string') u = (enc === 'binary' || enc === 'latin1' || enc === 'base64') ? Buffer.from(d, enc) : Buffer.from(d);
    else if (d instanceof ArrayBuffer) u = new Uint8Array(d);
    else if (ArrayBuffer.isView(d)) u = new Uint8Array(d.buffer, d.byteOffset, d.byteLength);
    else u = Buffer.from(String(d));
    let s = ''; for (let i = 0; i < u.length; i += 8192) s += String.fromCharCode.apply(null, u.subarray(i, i + 8192));
    return btoa(s);
  }
  function mkStat(r) {
    return { size: r.size, mtime: new Date(r.mtimeMs), mtimeMs: r.mtimeMs, ctime: new Date(r.mtimeMs), atime: new Date(r.mtimeMs), birthtime: new Date(r.mtimeMs),
      isFile: () => r.isFile, isDirectory: () => r.isDir, isSymbolicLink: () => false };
  }
  const fs = {
    existsSync(p) { try { return fsCall('exists', abs(p)).result; } catch (_) { return false; } },
    readFileSync(p, o) { const r = fsCall('read', abs(p)); return T.quiet(() => decodeData(r, o)); },
    writeFileSync(p, d, o) { fsCall('write', abs(p), { b64: T.quiet(() => encodeData(d, o)) }); },
    appendFileSync(p, d, o) { fsCall('append', abs(p), { b64: T.quiet(() => encodeData(d, o)) }); },
    mkdirSync(p, o) { fsCall('mkdir', abs(p), { recursive: !!(o && o.recursive) }); },
    readdirSync(p) { return fsCall('readdir', abs(p)).result; },
    statSync(p) { return mkStat(fsCall('stat', abs(p))); },
    lstatSync(p) { return mkStat(fsCall('stat', abs(p))); },
    unlinkSync(p) { fsCall('unlink', abs(p)); },
    rmdirSync(p) { fsCall('rmdir', abs(p)); },
    rmSync(p) { fsCall('unlink', abs(p)); },
    renameSync(a, b) { fsCall('rename', abs(a), { to: abs(b) }); },
    copyFileSync(a, b) { fsCall('copy', abs(a), { to: abs(b) }); },
    accessSync(p) { if (!fs.existsSync(p)) { const e = new Error('ENOENT'); e.code = 'ENOENT'; throw e; } },
    constants: { F_OK: 0, R_OK: 4, W_OK: 2, X_OK: 1 },
  };
  // callback + promise variants built on the sync ones
  const cbify = (fn) => function (...a) {
    const cb = typeof a[a.length - 1] === 'function' ? a.pop() : null;
    let res, err = null; try { res = fn(...a); } catch (e) { err = e; }
    if (cb) setTimeout(() => cb(err, res), 0);
  };
  for (const [n, s] of [['readFile', 'readFileSync'], ['writeFile', 'writeFileSync'], ['appendFile', 'appendFileSync'], ['mkdir', 'mkdirSync'], ['readdir', 'readdirSync'],
    ['stat', 'statSync'], ['lstat', 'lstatSync'], ['unlink', 'unlinkSync'], ['rmdir', 'rmdirSync'], ['rename', 'renameSync'], ['copyFile', 'copyFileSync'], ['access', 'accessSync']]) fs[n] = cbify(fs[s]);
  fs.exists = (p, cb) => setTimeout(() => cb(fs.existsSync(p)), 0);
  fs.promises = {};
  for (const n of ['readFile', 'writeFile', 'appendFile', 'mkdir', 'readdir', 'stat', 'lstat', 'unlink', 'rmdir', 'rename', 'copyFile', 'access'])
    fs.promises[n] = (...a) => new Promise((res, rej) => { try { res(fs[n + 'Sync'](...a)); } catch (e) { rej(e); } });

  const os = {
    platform: () => 'linux', type: () => 'Linux', release: () => '6.0.0', arch: () => 'x64', homedir: () => '/home/user',
    tmpdir: () => '/tmp', hostname: () => 'localhost', EOL: '\n', cpus: () => [], totalmem: () => 4294967296, freemem: () => 2147483648,
    userInfo: () => ({ username: 'user', homedir: '/home/user' }), endianness: () => 'LE', networkInterfaces: () => ({}),
  };
  class EventEmitter {
    on() { return this; } once() { return this; } off() { return this; } addListener() { return this; } removeListener() { return this; }
    removeAllListeners() { return this; } emit() { return false; } listeners() { return []; } setMaxListeners() { return this; }
  }
  const util = { inspect: (v) => { try { return JSON.stringify(v); } catch (_) { return String(v); } }, format: (...a) => a.join(' '), inherits(c, s) { Object.setPrototypeOf(c.prototype, s.prototype); }, promisify: (f) => (...a) => new Promise((res, rej) => f(...a, (e, r) => e ? rej(e) : res(r))), TextDecoder, TextEncoder };

  // ------------------------------------------------------------ NW.js objects
  let manifest = {};
  try { manifest = JSON.parse(fs.readFileSync(ROOT + '/package.json', 'utf8')); } catch (_) {}
  const winObj = {
    get title() { return T.quiet(() => document.title); }, x: 0, y: 0, width: 816, height: 624, zoomLevel: 0, isFullscreen: false, isKioskMode: false,
    on() { return winObj; }, once() { return winObj; }, removeListener() { return winObj; }, removeAllListeners() { return winObj; },
    show() {}, hide() {}, focus() {}, blur() {}, close() {}, reload() {}, reloadIgnoringCache() {}, reloadDev() {},
    maximize() {}, minimize() {}, restore() {}, unmaximize() {},
    enterFullscreen() { winObj.isFullscreen = true; }, leaveFullscreen() { winObj.isFullscreen = false; }, toggleFullscreen() { winObj.isFullscreen = !winObj.isFullscreen; },
    enterKioskMode() {}, leaveKioskMode() {}, toggleKioskMode() {},
    setResizable() {}, setAlwaysOnTop() {}, setPosition() {}, setMinimumSize() {}, setMaximumSize() {}, setShowInTaskbar() {},
    resizeTo(w, h) { winObj.width = w; winObj.height = h; }, resizeBy() {}, moveTo() {}, moveBy() {},
    showDevTools() {}, closeDevTools() {}, isDevToolsOpen: () => false, requestAttention() {}, setProgressBar() {}, setBadgeLabel() {},
    capturePage() {}, eval() {}, get window() { return G; }, menu: null, cookies: {},
  };
  const nwApp = {
    argv: [], fullArgv: [], filteredArgv: [], manifest, dataPath: '/home/user/.config/game', startPath: ROOT,
    quit() {}, closeAllWindows() {}, clearCache() {}, crashBrowser() {}, crashRenderer() {}, getProxyForURL() { return 'DIRECT'; },
    setProxyConfig() {}, registerGlobalHotKey() {}, unregisterGlobalHotKey() {}, on() {}, addOriginAccessWhitelistEntry() {},
  };
  const nw = {
    Window: { get: () => winObj, open() { return winObj; } },
    App: nwApp,
    Shell: { openExternal() {}, openItem() {}, showItemInFolder() {} },
    Screen: { Init() {}, screens: [{ id: 0, bounds: { x: 0, y: 0, width: 1920, height: 1080 }, work_area: { x: 0, y: 0, width: 1920, height: 1040 }, scaleFactor: 1 }], on() {} },
    Clipboard: { get: () => ({ get: () => '', set() {}, clear() {} }) },
    Menu: class { constructor() { this.items = []; } append(i) { this.items.push(i); } popup() {} createMacBuiltin() {} },
    MenuItem: class { constructor(o) { O.assign(this, o); } },
    Tray: class { constructor() {} remove() {} },
    process: null,
  };
  const nwgui = nw; // NW.js 0.12 style: require('nw.gui')
  const proc = {
    platform: 'linux', arch: 'x64', pid: 1, title: 'nw', version: 'v8.9.0',
    versions: { node: '8.9.0', nw: '0.29.0', 'node-webkit': '0.29.0', chromium: '65.0.3325.146', v8: '6.5.254.40' },
    env: { HOME: '/home/user' }, argv: ['/game/nw', MAIN], execArgv: [], execPath: ROOT + '/nw',
    mainModule: { filename: MAIN, id: '.', paths: [] }, release: { name: 'node' }, type: 'renderer',
    cwd: () => ROOT, chdir() {}, exit() {}, on() { return proc; }, once() { return proc; }, removeListener() { return proc; },
    emit() { return false; }, nextTick: (fn, ...a) => queueMicrotask(() => fn(...a)), hrtime: Object.assign((p) => { const n = performance.now(); const s = Math.floor(n / 1000), ns = Math.floor((n % 1000) * 1e6); return p ? [s - p[0], ns - p[1]] : [s, ns]; }, { bigint: () => BigInt(Math.floor(performance.now() * 1e6)) }),
    memoryUsage: () => ({ rss: 1e8, heapTotal: 5e7, heapUsed: 4e7, external: 0 }), uptime: () => performance.now() / 1000,
    stdout: { write() { return true; } }, stderr: { write() { return true; } },
  };
  nw.process = proc;

  // ------------------------------------------------------------ recording proxies
  const fnCache = new WeakMap();
  function sigFor(pathKey, args) {
    let s = '';
    for (let i = 0; i < args.length; i++) {
      const a = args[i];
      let x;
      if (typeof a === 'string' && /^(fs|fs\.promises)\./.test(pathKey) && (i === 0 || (i === 1 && /rename|copy/.test(pathKey)))) x = 'path:' + pathClass(a);
      else if (typeof a === 'string' && (a.length <= 24) && /^(require|path|os)\b/.test(pathKey)) x = '"' + a + '"';
      else if (a && typeof a === 'object' && !ArrayBuffer.isView(a) && !Array.isArray(a)) x = '{' + O.keys(a).map((k) => k + (typeof a[k] === 'string' ? '=' + a[k] : typeof a[k] === 'boolean' ? '=' + a[k] : '')).join(',') + '}';
      else x = t([a]);
      s += (i ? ',' : '') + x;
    }
    return s;
  }
  function pathClass(p) {
    let s = path.resolve(p);
    if (s.startsWith(ROOT + '/')) s = s.slice(ROOT.length + 1); else if (s === ROOT) return '(root)'; else return '(outside)' + s;
    const segs = s.split('/'); const f = segs.pop(); const i = f.lastIndexOf('.');
    return (segs.length ? segs.slice(0, 2).join('/') + '/' : '') + (i > 0 ? '*' + f.slice(i) : f.replace(/\d+/g, '#'));
  }
  function rp(name, target) {
    return new Proxy(target, {
      get(tg, k, r) {
        if (typeof k !== 'string' || k === 'then' && !(k in tg)) return R.get(tg, k, r);
        const has = k in tg;
        T.rec('node:' + name + '.' + k + (has ? '' : ' (MISSING)'));
        const v = R.get(tg, k, r);
        if (typeof v === 'function' && !/^[A-Z]/.test(k)) {
          let m = fnCache.get(tg); if (!m) { m = new Map(); fnCache.set(tg, m); }
          if (m.has(k) && m.get(k)[0] === v) return m.get(k)[1];
          const key = 'node:' + name + '.' + k + '()';
          const w = function (...a) { T.rec(key, () => sigFor(name + '.' + k, a)); return R.apply(v, tg, a); };
          m.set(k, [v, w]); return w;
        }
        if (v && typeof v === 'object' && !ArrayBuffer.isView(v) && !(v instanceof Date) && v !== G) return rp(name + '.' + k, v);
        return v;
      },
      set(tg, k, v) { if (typeof k === 'string') T.rec('node:' + name + '.' + k + ' [set]'); tg[k] = v; return true; },
      has(tg, k) { const h = k in tg; if (typeof k === 'string') T.rec('node:' + name + ' has ' + k + (h ? '' : ' (MISSING)')); return h; },
    });
  }
  function missingModule(n) {
    const f = function () { T.rec('node:' + n + '() (MISSING MODULE called)'); throw new Error('module ' + n + ' is not available'); };
    return new Proxy(f, {
      get(tg, k) { if (typeof k === 'string') T.rec('node:' + n + '.' + k + ' (MISSING MODULE)'); return k === 'then' ? undefined : missingModule(n + '.' + String(k)); },
      apply() { T.rec('node:' + n + '() (MISSING MODULE called)'); throw new Error(n + ' is not available'); },
      construct() { T.rec('new node:' + n + ' (MISSING MODULE)'); throw new Error(n + ' is not available'); },
    });
  }
  const modules = { fs, path, os, 'nw.gui': nwgui, util, events: EventEmitter, buffer: { Buffer } };
  const proxied = {};
  for (const k in modules) proxied[k] = rp(k, modules[k]);
  function require(n) {
    T.rec('node:require()', () => '"' + n + '"');
    const k = String(n).replace(/^node:/, '');
    return Object.hasOwn(proxied, k) ? proxied[k] : missingModule('require("' + n + '")');
  }
  require.resolve = (n) => { T.rec('node:require.resolve()', () => '"' + n + '"'); return n; };
  require.cache = {};
  require.main = proc.mainModule;

  const def = (n, v) => O.defineProperty(G, n, { value: v, writable: true, configurable: true, enumerable: false });
  T.quiet(() => {
    def('require', require);
    def('process', rp('process', proc));
    def('nw', rp('nw', nw));
    def('global', rp('global', { process: proc, Buffer, setTimeout, setInterval, clearTimeout, clearInterval, console }));
    def('Buffer', new Proxy(Buffer, {
      get(tg, k, r) { if (typeof k === 'string' && k !== 'prototype') T.rec('node:Buffer.' + k + ((k in tg) ? '' : ' (MISSING)')); return R.get(tg, k, r); },
      construct(tg, a) { T.rec('new node:Buffer', () => t(a)); return R.construct(tg, a); },
    }));
  });
})();
