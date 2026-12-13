// Array.prototype.sort (patches/quickjs-bellard/0006): stable, correct at every run boundary, and
// in V8's order for comparators that answer 1 for equal keys both ways (YEP_ItemCore sorts its
// independent items so; V8 keeps their order). Expected values checked against V8 (Node).
// Prints "RESULT: all N passed" on success.
const out = [];
const t = (name, got, want) => { if (got !== want) out.push(`FAIL ${name}: got ${JSON.stringify(got)} want ${JSON.stringify(want)}`); else out.push('ok ' + name); };
let seed = 7;
const rnd = () => { seed = (seed * 1103515245 + 12345) & 0x7fffffff; return seed; };
for (const n of [0, 1, 2, 7, 8, 9, 15, 16, 17, 31, 64, 100, 1000, 1023, 1025, 5000]) {
  const a = [];
  for (let i = 0; i < n; i++) a.push({ k: rnd() % 50, i });
  const s = a.slice().sort((x, y) => x.k - y.k);
  let ok = s.length === n;
  for (let i = 1; i < n; i++) if (s[i - 1].k > s[i].k || (s[i - 1].k === s[i].k && s[i - 1].i > s[i].i)) ok = false;
  t('stable ' + n, ok, true);
  const d = a.map((o) => o.k).sort();
  ok = true;
  for (let i = 1; i < n; i++) if (String(d[i - 1]) > String(d[i])) ok = false;
  t('default order ' + n, ok, true);
}
const yep = (a, b) => (a.b < b.b ? -1 : a.b >= b.b ? 1 : 0);
const items = [];
for (let id = 3041; id <= 3050; id++) items.push({ id, b: 75 });
t('1 for equal keys keeps order', items.slice().sort(yep).map((o) => o.id).join(','), '3041,3042,3043,3044,3045,3046,3047,3048,3049,3050');
const many = [];
for (let id = 0; id < 40; id++) many.push({ id, b: id < 20 ? 2 : 1 });
t('1 for equal keys, two keys', many.sort(yep).map((o) => o.id).join(','),
  '20,21,22,23,24,25,26,27,28,29,30,31,32,33,34,35,36,37,38,39,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19');
t('descending', [5, 1, 4, 2, 3, 9, 8, 7, 6, 0, 11, 10].sort((a, b) => b - a).join(','), '11,10,9,8,7,6,5,4,3,2,1,0');
const u = [3, undefined, 1, , 2].sort();
t('undefined and holes last', JSON.stringify(u) + ' ' + u.length + ' ' + (4 in u), '[1,2,3,null,null] 5 false');
let threw = false;
try { [3, 2, 1, 4, 5, 6, 7, 8, 9, 10].sort(() => { throw new Error('x'); }); } catch (e) { threw = e.message === 'x'; }
t('comparator throws', threw, true);
t('strings', ['b', 'a', 'c', 'B'].sort().join(''), 'Babc');
console.log(out.join('\n'));
console.log(out.some(l => l.startsWith('FAIL')) ? 'RESULT: FAIL' : 'RESULT: all ' + out.length + ' passed');
