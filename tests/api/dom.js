// index.html parsing, scripts (order, currentScript, dynamic load/error), elements, selectors.
test('index.html: head, body attributes, title, parsed elements', () => {
  eq(document.title, 'mvmz api tests');
  eq(document.body.style.backgroundColor, 'black');
  const box = document.getElementById('box');
  ok(box, '#box'); eq(box.className, 'a b'); eq(box.dataset.kind, 'test');
  eq(box.querySelector('.inner').textContent, 'hi');
  eq(document.readyState, 'complete');
});
test('parser scripts ran in order with currentScript; template script skipped', () => {
  eq(window.__order.slice(0, 2), ['first:js/first.js', 'inline']);
  eq(window.__templateRan, undefined);
  eq(document.currentScript, null);
});
test('dynamic scripts load in insertion order, then fire load; errors fire error', async () => {
  const events = [];
  const add = (src) => new Promise((res) => {
    const s = document.createElement('script');
    s.src = src; s.async = false;
    s.onload = () => { events.push('load:' + src); res(); };
    s.onerror = () => { events.push('error:' + src); res(); };
    document.body.appendChild(s);
  });
  let reported = null;
  const onerr = (e) => { reported = e.error && e.error.message; e.preventDefault(); };
  window.addEventListener('error', onerr);
  await Promise.all([add('js/dyn1.js'), add('js/dyn2.js'), add('js/missing.js'), add('js/broken.js')]);
  window.removeEventListener('error', onerr);
  eq(window.__order.slice(2), ['dyn1', 'dyn2']);
  // a script that throws still fires load (the error goes to window.onerror), as in Chrome
  eq(events, ['load:js/dyn1.js', 'load:js/dyn2.js', 'error:js/missing.js', 'load:js/broken.js']);
  eq(reported, 'thrown by broken.js');
});
test('tree operations', () => {
  const d = document.createElement('div'), a = document.createElement('p'), b = document.createElement('p');
  d.appendChild(a); d.insertBefore(b, a);
  eq(d.children.length, 2); eq(d.firstChild, b); eq(a.previousSibling, b); eq(b.nextElementSibling, a);
  const f = document.createDocumentFragment(); f.appendChild(document.createElement('i')); f.appendChild(document.createElement('i'));
  d.appendChild(f);
  eq([d.childNodes.length, f.childNodes.length], [4, 0]);
  d.removeChild(a);
  eq(d.contains(a), false);
  throws(() => d.removeChild(a));
  b.remove(); eq(b.parentNode, null);
  eq(document.body.contains(d), false); eq(d.isConnected, false);
});
test('selectors', () => {
  const root = document.createElement('section');
  root.innerHTML = '';
  for (const [tag, id, cls] of [['div', 'x', 'k one'], ['span', '', 'k'], ['div', '', 'two']]) {
    const e = document.createElement(tag); if (id) e.id = id; e.className = cls; root.appendChild(e);
  }
  root.lastChild.appendChild(Object.assign(document.createElement('b'), { className: 'deep' }));
  document.body.appendChild(root);
  eq(root.querySelectorAll('.k').length, 2);
  eq(root.querySelector('div.two').tagName, 'DIV');
  eq(root.querySelector('#x').className, 'k one');
  eq(root.querySelectorAll('div, span').length, 3);
  eq(document.querySelector('section .deep').className, 'deep');
  eq(document.querySelector('section > nothing'), null);
  ok(root.firstChild.matches('div.k.one'));
  eq(root.querySelector('.deep').closest('section'), root);
  eq(document.getElementsByClassName('deep').length, 1);
  root.remove();
});
test('attributes, classList, style, dataset, innerHTML', () => {
  const e = document.createElement('div');
  e.setAttribute('data-foo-bar', '1'); e.setAttribute('id', 'q'); e.setAttribute('style', 'width: 10px; z-index: 3');
  eq([e.dataset.fooBar, e.id, e.style.width, e.style.zIndex, e.getAttribute('missing')], ['1', 'q', '10px', '3', null]);
  e.classList.add('a', 'b'); e.classList.remove('a'); e.classList.toggle('c');
  eq(e.className, 'b c'); ok(e.classList.contains('c'));
  e.style.setProperty('background-color', 'red');
  eq(e.style.backgroundColor, 'red'); eq(e.style.getPropertyValue('background-color'), 'red');
  e.innerHTML = 'a<br>b &amp; <b>c</b>';
  eq(e.textContent, 'a\nb & c');
});
test('canvas sizes and contexts', () => {
  const c = document.createElement('canvas');
  eq([c.width, c.height], [300, 150]);
  c.width = 64; c.height = 32;
  const g = c.getContext('2d');
  ok(g && g.canvas === c);
  eq(c.getContext('webgl'), null, 'a 2d canvas has no webgl context');
  eq(document.createElement('canvas').getContext('webgl2'), null);
  ok(g.measureText('abc').width > 0);
  const w = document.createElement('canvas').getContext('webgl');
  ok(w instanceof WebGLRenderingContext); eq(w.TRIANGLES, 4); eq(WebGLRenderingContext.ARRAY_BUFFER, 34962);
});
test('window properties', () => {
  ok(window === globalThis && window.window === window && self === window);
  eq([innerWidth, innerHeight, devicePixelRatio], [1920, 1080, 1]);
  ok(navigator.userAgent.includes('Chrome')); eq(navigator.platform, 'Win32');
  eq(navigator.getGamepads().length, 4);
  eq('WebGL2RenderingContext' in window, false); eq('Worker' in window, false);
  ok(window.indexedDB, 'MZ needs a truthy indexedDB'); eq(window.IDBKeyRange, undefined);
  ok(document.fonts.check('10px TestFont'));
  eq(document.fonts.size, 1, '@font-face from the inline <style>');
});
test('localStorage, also as properties', () => {
  localStorage.clear();
  localStorage.setItem('a', 1);
  localStorage.b = 'two';
  eq([localStorage.getItem('a'), localStorage.b, localStorage.length, localStorage.getItem('none')], ['1', 'two', 2, null]);
  eq(Object.keys(localStorage).sort(), ['a', 'b']);
  delete localStorage.a;
  eq(localStorage.getItem('a'), null);
  localStorage.clear();
});
test('images: load, size, error, decode()', async () => {
  const img = new Image();
  const r = await new Promise((res) => { img.onload = () => res('load'); img.onerror = () => res('error'); img.src = 'img/red.png'; });
  eq([r, img.naturalWidth, img.naturalHeight, img.width, img.complete], ['load', 3, 2, 3, true]);
  const bad = new Image();
  eq(await new Promise((res) => { bad.onload = () => res('load'); bad.onerror = () => res('error'); bad.src = 'img/none.png'; }), 'error');
  const blobImg = new Image();
  blobImg.src = URL.createObjectURL(new Blob([await (await fetch('img/Red.png')).arrayBuffer()]));
  await blobImg.decode();
  eq(blobImg.naturalWidth, 3);
});
test('Web Audio stand-in: context and decodeAudioData error path', async () => {
  const ac = new AudioContext();
  ok(ac.currentTime >= 0); eq(ac.state, 'running');
  const g = ac.createGain(); g.gain.value = 0.5; g.connect(ac.destination);
  let failed = false;
  try { await ac.decodeAudioData(new ArrayBuffer(8)); } catch (e) { failed = e.name === 'EncodingError'; }
  ok(failed, 'garbage does not decode');
});
// DejaVu Sans Mono: every advance is 1233/2048 em
const MONO = 1233 / 2048;
test('a FontFace added by script loads when canvas text uses it (review finding 6)', async () => {
  const f = new FontFace('Added', 'url(fonts/DejaVuSansMono.ttf)');
  document.fonts.add(f);
  eq(f.status, 'unloaded', 'add() alone does not load, as in Chrome');
  eq(document.fonts.check('20px Added'), false);
  const g = document.createElement('canvas').getContext('2d');
  g.font = '20px Added, sans-serif';
  eq(f.status, 'loaded', 'setting ctx.font loads it');
  ok(document.fonts.check('20px Added'));
  ok(Math.abs(g.measureText('abcd').width - 4 * 20 * MONO) < 0.01, 'measured with the face: ' + g.measureText('abcd').width);
  await f.loaded;
  // font set before the face was added: the first draw loads it
  const g2 = document.createElement('canvas').getContext('2d');
  g2.font = '10px Later';
  const f2 = new FontFace('Later', 'url(fonts/DejaVuSansMono.ttf)');
  document.fonts.add(f2);
  g2.fillText('x', 0, 10);
  eq(f2.status, 'loaded', 'fillText loads it');
  ok(Math.abs(g2.measureText('xy').width - 2 * 10 * MONO) < 0.01);
  // a face that is never used stays unloaded
  const f3 = new FontFace('Unused', 'url(fonts/DejaVuSansMono.ttf)');
  document.fonts.add(f3); g2.fillText('x', 0, 10);
  eq(f3.status, 'unloaded');
  eq((await document.fonts.load('10px Unused')).length, 1, 'document.fonts.load loads it');
  eq(f3.status, 'loaded');
});
runAfterLoad();
