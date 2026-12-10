// error.stack starts with V8's "Name: message" line (patches/quickjs/0003). Expected values
// checked against V8 (Node 26). Prints "RESULT: all N passed" on success.
const out = [];
const t = (name, got, want) => { if (got !== want) out.push(`FAIL ${name}: got ${JSON.stringify(got)} want ${JSON.stringify(want)}`); else out.push('ok ' + name); };
const first = (e) => String(e.stack).split('\n')[0];
t('Error', first(new Error('boom')), 'Error: boom');
t('TypeError', first(new TypeError('x')), 'TypeError: x');
t('no message', first(new Error()), 'Error');
let caught; try { null.x; } catch (e) { caught = e; }
t('engine error has a message line', /^TypeError: ./.test(first(caught)), true);
t('engine error frames follow', /\n    at /.test(caught.stack), true);
const e1 = new Error('m'); e1.name = 'Ignored'; t('name set before first read', first(e1), 'Ignored: m');
class My extends Error { constructor() { super('c'); this.name = 'My'; } }
t('subclass name in constructor', first(new My()), 'My: c');
class N extends Error {} N.prototype.name = 'NN'; t('prototype name', first(new N('q')), 'NN: q');
const o = {}; Error.captureStackTrace(o); t('captureStackTrace on a plain object', first(o), 'Error');
const e2 = new Error('keep'); const s1 = e2.stack; e2.name = 'Later'; t('stable after first read', e2.stack, s1);
const e3 = new Error(''); e3.name = ''; t('empty name and message', first(e3), '');
const e4 = new Error('only'); e4.name = ''; t('empty name', first(e4), 'only');
e2.stack = 'custom'; t('stack setter', e2.stack, 'custom');
console.log(out.join('\n'));
console.log(out.some(l => l.startsWith('FAIL')) ? 'RESULT: FAIL' : 'RESULT: all ' + out.length + ' passed');
