// Events (capture, bubble, once, handleEvent, on* handlers, errors) and the event loop
// (timer order, intervals, microtasks between tasks, animation frames).
test('capture, target, bubble order', () => {
  const log = [];
  const outer = document.createElement('div'), inner = document.createElement('span');
  outer.appendChild(inner); document.body.appendChild(outer);
  document.addEventListener('ping', () => log.push('doc-bubble'));
  document.addEventListener('ping', () => log.push('doc-capture'), true);
  outer.addEventListener('ping', () => log.push('outer-capture'), { capture: true });
  outer.addEventListener('ping', () => log.push('outer-bubble'));
  inner.addEventListener('ping', () => log.push('target'));
  inner.dispatchEvent(new Event('ping', { bubbles: true }));
  eq(log, ['doc-capture', 'outer-capture', 'target', 'outer-bubble', 'doc-bubble']);
  log.length = 0;
  inner.dispatchEvent(new Event('ping'));   // no bubbles: capture + target only
  eq(log, ['doc-capture', 'outer-capture', 'target']);
});
test('once, duplicates, removal, handleEvent, stopImmediatePropagation', () => {
  const t = new EventTarget(), log = [];
  const f = () => log.push('f');
  t.addEventListener('x', f); t.addEventListener('x', f);   // added once
  t.addEventListener('x', () => log.push('once'), { once: true });
  t.addEventListener('x', { handleEvent: (e) => log.push('obj:' + e.type) });
  t.dispatchEvent(new Event('x')); t.dispatchEvent(new Event('x'));
  eq(log, ['f', 'once', 'obj:x', 'f', 'obj:x']);
  t.removeEventListener('x', f); log.length = 0;
  t.addEventListener('x', (e) => { log.push('a'); e.stopImmediatePropagation(); });
  t.addEventListener('x', () => log.push('b'));
  t.dispatchEvent(new Event('x'));
  eq(log, ['obj:x', 'a']);
});
test('on* handler, preventDefault, return false', () => {
  const el = document.createElement('div');
  el.onclick = () => false;
  const ev = new MouseEvent('click', { cancelable: true });
  eq(el.dispatchEvent(ev), false, 'dispatch result');
  eq(ev.defaultPrevented, true);
  const ev2 = new Event('click');   // not cancelable
  eq(el.dispatchEvent(ev2), true);
});
test('a throwing listener is reported, the next one runs', () => {
  const t = new EventTarget(), log = [];
  let reported = null;
  const onerr = (e) => { reported = e.error && e.error.message; e.preventDefault(); };
  window.addEventListener('error', onerr);
  t.addEventListener('x', () => { throw new Error('boom'); });
  t.addEventListener('x', () => log.push('second'));
  t.dispatchEvent(new Event('x'));
  window.removeEventListener('error', onerr);
  eq(log, ['second']); eq(reported, 'boom');
});
test('CustomEvent, KeyboardEvent fields', () => {
  const c = new CustomEvent('c', { detail: { a: 1 } });
  eq(c.detail, { a: 1 });
  const k = new KeyboardEvent('keydown', { keyCode: 13, key: 'Enter', shiftKey: true });
  eq([k.type, k.keyCode, k.key, k.shiftKey, k.ctrlKey], ['keydown', 13, 'Enter', true, false]);
});
test('timers run by due time, then id; args; clearTimeout', async () => {
  const log = [];
  setTimeout(() => log.push('b20'), 20);
  setTimeout(() => log.push('a0'), 0);
  setTimeout((x, y) => log.push('args:' + x + y), 0, 1, 2);
  const id = setTimeout(() => log.push('cleared'), 5);
  setTimeout(() => log.push('c20'), 20);
  clearTimeout(id);
  await new Promise((r) => setTimeout(r, 60));
  eq(log, ['a0', 'args:12', 'b20', 'c20']);
});
test('microtasks run after each task', async () => {
  const log = [];
  setTimeout(() => { log.push('t1'); Promise.resolve().then(() => log.push('m1')); }, 0);
  setTimeout(() => log.push('t2'), 0);
  await new Promise((r) => setTimeout(r, 30));
  eq(log, ['t1', 'm1', 't2']);
});
test('setInterval repeats until cleared', async () => {
  let n = 0;
  const id = setInterval(() => { if (++n === 3) clearInterval(id); }, 16);
  await new Promise((r) => setTimeout(r, 200));
  eq(n, 3);
});
test('requestAnimationFrame: one batch per frame, same timestamp, cancel inside the batch', async () => {
  const stamps = [], log = [];
  await new Promise((res) => {
    let second = 0;
    requestAnimationFrame((t) => { stamps.push(t); cancelAnimationFrame(second); });
    second = requestAnimationFrame(() => log.push('cancelled one ran'));
    requestAnimationFrame((t) => { stamps.push(t); requestAnimationFrame((t2) => { stamps.push(t2); res(); }); });
  });
  eq(log, []);
  eq(stamps[0], stamps[1], 'same frame');
  ok(stamps[2] > stamps[1], 'next frame later');
  ok(typeof stamps[0] === 'number', 'timestamp is a number');
});
test('performance.now and Date.now move forward', async () => {
  const p = performance.now(), d = Date.now();
  await frames(3);
  ok(performance.now() > p); ok(Date.now() >= d);
});
test('queueMicrotask, setImmediate', async () => {
  const log = [];
  setImmediate(() => log.push('immediate'));
  queueMicrotask(() => log.push('micro'));
  await new Promise((r) => setTimeout(r, 20));
  eq(log, ['micro', 'immediate']);
});
test('unhandled error in a timer goes to window.onerror', async () => {
  let got = null;
  window.onerror = (msg, src, line, col, err) => { got = err && err.message; return true; };
  setTimeout(() => { throw new Error('timer boom'); }, 0);
  await new Promise((r) => setTimeout(r, 20));
  window.onerror = null;
  eq(got, 'timer boom');
});
test('console formats like Chrome', () => {
  console.log('%c styled %s %d', 'color: red', 'text', 42.9, { a: 1 });   // log line only; must not throw
});
runAfterLoad();
