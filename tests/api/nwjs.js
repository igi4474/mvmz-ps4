// NW.js / Node side: path, Buffer, fs (on the build tree's copy of the fixture), process,
// require, nw, global. Expected values are Node's (path.posix).
const path = require('path'), fs = require('fs');
const DIR = path.dirname(process.mainModule.filename);
test('path', () => {
  eq(path.join('a', 'b', '../c'), 'a/c');
  eq(path.join('/a/', 'b/'), '/a/b/');
  eq(path.join(), '.'); eq(path.normalize(''), '.');
  eq(path.normalize('a//b/./c/..'), 'a/b');
  eq(path.normalize('/../x'), '/x');
  eq(path.dirname('/a/b/'), '/a'); eq(path.dirname('a'), '.'); eq(path.dirname('/a'), '/');
  eq(path.basename('/a/b.txt', '.txt'), 'b'); eq(path.basename('/a/b/'), 'b');
  eq(path.extname('a.b.c'), '.c'); eq(path.extname('.bashrc'), ''); eq(path.extname('a.'), '.');
  eq(path.relative('/a/b/c', '/a/d'), '../../d');
  eq(path.resolve('/a', 'b', '../c'), '/a/c');
  eq(path.parse('/home/u/f.txt'), { root: '/', dir: '/home/u', base: 'f.txt', ext: '.txt', name: 'f' });
  eq(path.isAbsolute('/x'), true); eq(path.isAbsolute('x'), false);
  eq(path.join('C:\\Games\\x', 'save'), 'C:/Games/x/save', 'backslashes read as separators');
});
test('Buffer', () => {
  eq(Buffer.from('héllo').toString('base64'), 'aMOpbGxv');
  eq(Buffer.from('aMOpbGxv', 'base64').toString(), 'héllo');
  eq(Buffer.from([1, 255]).toString('hex'), '01ff');
  eq(Buffer.from('01ff', 'hex').length, 2);
  eq(Buffer.concat([Buffer.from('a'), Buffer.from('bc')]).toString(), 'abc');
  eq(Buffer.byteLength('é'), 2);
  const b = Buffer.from('abcd'), s = b.slice(1, 3);
  s[0] = 120; eq(b.toString(), 'axcd', 'slice shares memory');
  ok(Buffer.isBuffer(s)); ok(b instanceof Uint8Array);
  eq(Buffer.alloc(3, 7).toJSON(), { type: 'Buffer', data: [7, 7, 7] });
  eq(Buffer.from('\xff\x00', 'latin1').toString('latin1'), '\xff\x00');
  throws(() => Buffer.from('x', 'nope'), (e) => eq(e.code, 'ERR_UNKNOWN_ENCODING'));
});
test('fs: mkdir, write, read, stat, readdir, rename, unlink', () => {
  const save = path.join(DIR, 'save');
  if (fs.existsSync(save)) fs.rmSync(save, { recursive: true });
  eq(fs.mkdirSync(save + '/deep/er', { recursive: true }), save + '/deep/er');
  fs.writeFileSync(save + '/a.txt', 'héllo');
  eq(fs.readFileSync(save + '/a.txt', 'utf8'), 'héllo');
  eq(fs.readFileSync(save + '/a.txt', { encoding: 'utf8' }), 'héllo');
  const buf = fs.readFileSync(save + '/a.txt');
  ok(Buffer.isBuffer(buf)); eq(buf.length, 6);
  fs.writeFileSync(save + '/b.bin', new Uint8Array([0, 1, 2]));
  fs.appendFileSync(save + '/b.bin', Buffer.from([3]));
  eq(Array.from(fs.readFileSync(save + '/b.bin')), [0, 1, 2, 3]);
  const st = fs.statSync(save + '/a.txt');
  eq([st.isFile(), st.isDirectory(), st.size], [true, false, 6]);
  ok(fs.statSync(save).isDirectory());
  eq(fs.readdirSync(save), ['a.txt', 'b.bin', 'deep']);
  eq(fs.readdirSync(save, { withFileTypes: true }).map((d) => d.name + (d.isDirectory() ? '/' : '')), ['a.txt', 'b.bin', 'deep/']);
  fs.renameSync(save + '/a.txt', save + '/c.txt');
  eq([fs.existsSync(save + '/a.txt'), fs.existsSync(save + '/c.txt')], [false, true]);
  fs.copyFileSync(save + '/c.txt', save + '/d.txt');
  eq(fs.readFileSync(save + '/d.txt', 'utf8'), 'héllo');
  fs.unlinkSync(save + '/c.txt');
  eq(fs.existsSync(save + '/c.txt'), false);
  ok(fs.existsSync(DIR + '/DATA/TEST.JSON'), 'case-insensitive');
});
test('fs: Node-style errors, confinement', () => {
  throws(() => fs.readFileSync(DIR + '/save/none.txt'), (e) => { eq([e.code, e.syscall, e.errno], ['ENOENT', 'open', -2]); ok(e.message.startsWith('ENOENT: no such file or directory, open ')); });
  throws(() => fs.writeFileSync('/etc/mvmz-test', 'x'), (e) => eq(e.code, 'EACCES'));
  throws(() => fs.readFileSync(DIR + '/../../../../../../../etc/passwd'), (e) => eq(e.code, 'EACCES'));
  throws(() => fs.mkdirSync(DIR + '/save'), (e) => eq(e.code, 'EEXIST'));
  throws(() => fs.rmdirSync(DIR + '/save'), (e) => eq(e.code, 'ENOTEMPTY'));
  eq(fs.statSync(DIR + '/nope', { throwIfNoEntry: false }), undefined);
});
test('fs: a path with a NUL or too long is refused, not cut short (review finding 6)', () => {
  const sub = DIR + '/nulcase';
  fs.mkdirSync(sub, { recursive: true });
  throws(() => fs.writeFileSync(sub + '/a.txt\0.png', 'x'), (e) => eq(e.code, 'ERR_INVALID_ARG_VALUE'), 'NUL in a path');
  eq(fs.readdirSync(sub), [], 'nothing written under the cut name');
  const long = sub + '/' + 'd/'.repeat(600) + 'f.txt';
  throws(() => fs.writeFileSync(long, 'x'), (e) => eq(e.code, 'ENAMETOOLONG'), 'a path over 1023 bytes');
  throws(() => fs.readFileSync(long), (e) => eq(e.code, 'ENAMETOOLONG'), 'read');
  eq(fs.readdirSync(sub), [], 'nothing written');
  fs.rmdirSync(sub);
});
test('fs: callbacks and promises run later', async () => {
  let sync = true;
  const v = await new Promise((res, rej) => { fs.readFile(DIR + '/data/test.json', 'utf8', (e, d) => (e ? rej(e) : res([sync, d.length]))); sync = false; });
  eq(v, [false, 27]);
  eq(JSON.parse(await fs.promises.readFile(DIR + '/data/test.json', 'utf8')).a, 1);
  let err = null;
  try { await fs.promises.readFile(DIR + '/nope'); } catch (e) { err = e.code; }
  eq(err, 'ENOENT');
  eq(await new Promise((res) => fs.exists(DIR + '/index.html', res)), true);
});
test('process', () => {
  eq(process.platform, 'win32');
  ok(process.mainModule.filename.endsWith('/index.html'));
  eq(process.cwd(), DIR);
  ok(process.versions.node && process.versions.nw);
  const t = process.hrtime(); ok(Array.isArray(t) && t.length === 2);
  ok(typeof process.hrtime.bigint() === 'bigint');
  ok(process.memoryUsage().heapUsed > 0);
  eq(typeof process.env, 'object');
});
test('require, nw, global', () => {
  ok(require('fs') === fs && require('node:path') === path);
  throws(() => require('child_process'), (e) => eq(e.code, 'MODULE_NOT_FOUND'));
  const gui = require('nw.gui');
  ok(gui === nw);
  eq(gui.Window.get().title, 'API tests');
  eq(nw.App.manifest.name, 'mvmz-api-fixture');
  ok(global !== window && global.window === window && global.process === process && global.global === global);
  const EE = require('events');
  const e = new EE(); let n = 0;
  e.once('x', (a) => { n += a; }); e.emit('x', 2); e.emit('x', 2);
  eq(n, 2);
  eq(require('util').format('%s=%d', 'a', 3), 'a=3');
  eq(require('os').platform(), 'win32');
});
test('crypto hashes, HMAC, PBKDF2', () => {
  const c = require('crypto'), h = (alg, d) => c.createHash(alg).update(d).digest('hex');
  eq(h('md5', ''), 'd41d8cd98f00b204e9800998ecf8427e');
  eq(h('md5', 'abc'), '900150983cd24fb0d6963f7d28e17f72');
  eq(h('sha1', 'abc'), 'a9993e364706816aba3e25717850c26c9cd0d89d');
  eq(h('sha224', 'abc'), '23097d223405d8228642a477bda255b32aadbce4bda0b3f7e36c9da7');
  eq(h('sha256', ''), 'e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855');
  eq(h('sha256', 'abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq'), '248d6a61d20638b8e5c026930c3e6039a33ce45964ff2167f6ecedd419db06c1', '56 bytes: padding spills into a second block');
  eq(h('sha256', 'a'.repeat(1000000)), 'cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0');
  eq(h('sha384', 'abc'), 'cb00753f45a35e8bb5a03d699ac65007272c32ab0eded1631a8b605a43ff5bed8086072ba1e7cc2358baeca134c825a7');
  eq(h('sha512', 'abc'), 'ddaf35a193617abacc417349ae20413112e6fa4e89a97ea20a9eeee64b55d39a2192992a274fc1a836ba3c23a3feebbd454d4423643ce80e2a9ac94fa54ca49f');
  eq(c.createHash('SHA256').update('a').update(Buffer.from('bc')).digest('base64'), 'ungWv48Bz+pBQUDeXa4iI7ADYaOWF3qctBD/YfIAFa0=', 'chunks, name case, base64');
  ok(c.createHash('sha256').update('abc').digest() instanceof Buffer);
  throws(() => c.createHash('whirlpool'), (e) => eq(e.message, 'Digest method not supported'));
  eq(c.createHmac('sha256', 'Jefe').update('what do ya want for nothing?').digest('hex'), '5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843');
  eq(c.createHmac('md5', 'Jefe').update('what do ya want for nothing?').digest('hex'), '750c783e6ab0b503eaa86e310a5db738');
  eq(c.pbkdf2Sync('password', 'salt', 1, 20, 'sha1').toString('hex'), '0c60c80f961f0e71f3a9b524af6012062fe037a6');
  eq(c.pbkdf2Sync('password', 'salt', 2, 20, 'sha1').toString('hex'), 'ea6c014dc72d6f8ccd1ed92ace1d41f0d8de8957');
  eq(c.randomBytes(16).length, 16);
  throws(() => c.createCipheriv('aes-128-cbc', Buffer.alloc(16), Buffer.alloc(16)), (e) => eq(e.code, 'ENOSYS'));
});
test('zlib', () => {
  const z = require('zlib');
  // byte-exact output of Node's zlib for 'hello'
  eq(z.inflateSync(Buffer.from('789ccb48cdc9c90700062c0215', 'hex')).toString(), 'hello');
  eq(z.gunzipSync(Buffer.from('1f8b0800000000000003cb48cdc9c9070086a6103605000000', 'hex')).toString(), 'hello');
  eq(z.unzipSync(Buffer.from('789ccb48cdc9c90700062c0215', 'hex')).toString(), 'hello');
  eq(z.inflateRawSync(Buffer.from('cb48cdc9c90700', 'hex')).toString(), 'hello');
  eq(z.crc32('hello'), 0x3610a686);
  let big = ''; for (let i = 0; i < 20000; i++) big += i.toString(36) + ',';
  for (const [d, i] of [['deflateSync', 'inflateSync'], ['deflateRawSync', 'inflateRawSync'], ['gzipSync', 'gunzipSync'], ['gzipSync', 'unzipSync']]) {
    const packed = z[d](big);
    ok(packed.length < big.length, d + ' output is smaller');
    eq(z[i](packed).toString(), big, d + ' -> ' + i);
  }
  eq(z.inflateSync(z.deflateSync('')).length, 0);
  eq(z.deflateSync('').toString('hex'), '789c030000000001', 'empty input: what Node writes');
  eq(z.gunzipSync(z.gzipSync('')).length, 0); eq(z.inflateRawSync(z.deflateRawSync('')).length, 0);
  ok(z.deflateSync('abc'.repeat(1000)).length < 60, 'repeats compress');
  eq(z.gzipSync('x').slice(0, 3).toString('hex'), '1f8b08');
  throws(() => z.inflateSync(Buffer.from('hello')), (e) => eq(e.code, 'Z_DATA_ERROR'));
  throws(() => z.inflateSync(Buffer.from('78', 'hex')), (e) => eq(e.code, 'Z_BUF_ERROR'));
});
test('zlib callbacks run later', async () => {
  const z = require('zlib');
  let sync = true;
  const r = await new Promise((res, rej) => { z.deflate('abc', (e, b) => (e ? rej(e) : res([sync, b]))); sync = false; });
  eq(r[0], false); eq(z.inflateSync(r[1]).toString(), 'abc');
});
test('Windows user profile on drive C:', () => {
  const os = require('os');
  eq(process.env.USERPROFILE, 'C:\\Users\\player'); eq(os.homedir(), process.env.USERPROFILE);
  eq(process.env.appdata, process.env.APPDATA, 'names read without regard to case');
  eq(process.env.APPDATA, 'C:\\Users\\player\\AppData\\Roaming');
  ok(fs.existsSync(process.env.APPDATA) && fs.existsSync(os.tmpdir()) && fs.existsSync('C:\\Users\\player\\Documents'));
  // folders built part by part from the drive, as some Windows games do
  const parts = (process.env.APPDATA + '\\MyGame\\Saves').split('\\');
  for (let i = 2; i <= parts.length; i++) { const d = path.join(...parts.slice(0, i)).replace(/\//g, '\\'); if (!fs.existsSync(d)) fs.mkdirSync(d); }
  fs.writeFileSync(process.env.APPDATA + '\\MyGame\\Saves\\file1.sav', 'data');
  eq(fs.readFileSync('c:/users/player/appdata/roaming/mygame/saves/file1.sav', 'utf8'), 'data');
  eq(fs.readdirSync(process.env.APPDATA + '\\MyGame'), ['Saves']);
  ok(!fs.existsSync(DIR + '/Users'), 'nothing lands in the game folder');
});
test('Steam (greenworks) addon and other native addons', () => {
  const gw = require('./greenworks/lib/greenworks-win64');
  eq(gw.initAPI(), false); eq(gw.isSteamRunning(), false); eq(gw.getAchievementNames(), []);
  ok(require('./greenworks/lib/greenworks-win64.node') === gw, 'cached');
  // what greenworks.js does with it
  const EE = require('events').EventEmitter;
  gw.__proto__ = EE.prototype; EE.call(gw);
  gw.Utils.move = () => 1; gw._steam_events.on = function () { gw.emit.apply(gw, arguments); };
  let got = 0; gw.on('steam-servers-connected', () => { got++; }); gw._steam_events.on('steam-servers-connected');
  eq(got, 1);
  eq(gw.someFutureCall(), undefined, 'unknown calls return undefined');
  eq(gw.then, undefined, 'not mistaken for a promise');
  fs.writeFileSync(DIR + '/native.node', 'MZ');
  throws(() => require('./native.node'), (e) => eq(e.code, 'ERR_DLOPEN_FAILED'));
  throws(() => require('./native'), (e) => eq(e.code, 'ERR_DLOPEN_FAILED'));
});
test('EventEmitter is a plain constructor', () => {
  const EE = require('events');
  function Old() { EE.call(this); } Old.prototype = Object.create(EE.prototype);
  const o = new Old(); let n = 0; o.on('a', (x) => { n += x; }); o.emit('a', 5); eq(n, 5);
  class New extends EE {} const c = new New(); c.once('b', () => { n++; }); c.emit('b'); c.emit('b'); eq(n, 6);
  eq(c.listenerCount('b'), 0); eq(Object.keys(c), ['_max']);
});
const loadScript = (src) => new Promise((res, rej) => { const s = document.createElement('script'); s.src = src; s.onload = res; s.onerror = rej; document.body.appendChild(s); });
test("require('crypto'/'zlib') fails for code that needs a part not implemented", async () => {
  await loadScript('js/node-needs.js');
  eq(window.__needs, { crypto: 'MODULE_NOT_FOUND', zlib: 'MODULE_NOT_FOUND' }, 'a script naming a cipher / zlib stream');
  await loadScript('js/node-hash.js');
  eq(window.__hash, 'ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad', 'hashes still there');
  eq(window.__inflated, 'abc');
  eq(window.__fromModule, 'MODULE_NOT_FOUND', 'a CommonJS module that names a cipher');
});
runAfterLoad();
