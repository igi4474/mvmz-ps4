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
runAfterLoad();
