// URLs, codecs, Blob, XMLHttpRequest, fetch, case-insensitive game files.
test('location and URL resolution', () => {
  ok(location.href.startsWith('file:///') && location.href.endsWith('/index.html'), location.href);
  const base = location.href.slice(0, location.href.lastIndexOf('/') + 1);
  eq(new URL('img/a.png', location.href).href, base + 'img/a.png');
  eq(new URL('../x/./y.png', 'file:///a/b/c.html').href, 'file:///a/x/y.png');
  eq(new URL('?q=1#h', 'file:///a/b.html').href, 'file:///a/b.html?q=1#h');
  const u = new URL('http://example.com:8080/p/a?x=1&y=two#frag');
  eq([u.protocol, u.hostname, u.port, u.pathname, u.search, u.hash, u.searchParams.get('y')], ['http:', 'example.com', '8080', '/p/a', '?x=1&y=two', '#frag', 'two']);
  eq(new URLSearchParams('a=1&b=x%20y').toString(), 'a=1&b=x%20y');
});
test('TextDecoder/TextEncoder, BOM, utf-16le, atob/btoa', () => {
  const e = new TextEncoder().encode('é€😀');
  eq(Array.from(e), [0xc3, 0xa9, 0xe2, 0x82, 0xac, 0xf0, 0x9f, 0x98, 0x80]);
  eq(new TextDecoder().decode(e), 'é€😀');
  eq(new TextDecoder().decode(new Uint8Array([0xef, 0xbb, 0xbf, 0x41])), 'A');
  eq(new TextDecoder('utf-8', { ignoreBOM: true }).decode(new Uint8Array([0xef, 0xbb, 0xbf, 0x41])), '﻿A');
  eq(new TextDecoder('utf-16le').decode(new Uint8Array([0x41, 0, 0x3d, 0xd8, 0x00, 0xde])), 'A😀');
  eq(new TextDecoder().decode(new DataView(new Uint8Array([0x61, 0x62]).buffer, 1)), 'b');
  eq(btoa('Hello, \xff'), 'SGVsbG8sIP8=');
  eq(atob('SGVsbG8sIP8='), 'Hello, \xff');
  throws(() => btoa('€'), (e) => eq(e.name, 'InvalidCharacterError'));
});
function xhr(url, type, async = true) {
  return new Promise((res) => {
    const x = new XMLHttpRequest();
    x.open('GET', url, async);
    if (type) x.responseType = type;
    x.onload = () => res({ ev: 'load', x });
    x.onerror = () => res({ ev: 'error', x });
    x.send();
  });
}
test('XHR text, json, arraybuffer', async () => {
  const t = await xhr('data/test.json');
  eq([t.ev, t.x.status, t.x.readyState, t.x.responseText], ['load', 200, 4, '{"a":1,"b":[true,null,"x"]}']);
  const j = await xhr('data/test.json', 'json');
  eq(j.x.response, { a: 1, b: [true, null, 'x'] });
  const b = await xhr('data/test.json', 'arraybuffer');
  ok(b.x.response instanceof ArrayBuffer); eq(b.x.response.byteLength, 27);
  throws(() => b.x.responseText, null, 'responseText with arraybuffer');
});
test('XHR on a missing file fails like NW.js (error event, status 0)', async () => {
  const r = await xhr('data/missing.json');
  eq([r.ev, r.x.status, r.x.readyState], ['error', 0, 4]);
});
test('XHR finds files case-insensitively; BOM stripped from text', async () => {
  const r = await xhr('DATA/mixed.txt');
  eq([r.ev, r.x.responseText], ['load', 'Mixed case file']);
  const enc = await xhr('data/Mixed%2ETXT');
  eq(enc.ev, 'load', 'percent-encoded name');
});
test('synchronous XHR', () => {
  const x = new XMLHttpRequest();
  x.open('GET', 'data/test.json', false);
  x.send();
  eq([x.status, JSON.parse(x.responseText).a], [200, 1]);
});
test('paths cannot leave the game folder', async () => {
  const r = await xhr('../../../../../../etc/passwd');
  eq(r.ev, 'error');
});
test('fetch: ok, json, missing rejects, body reader', async () => {
  const r = await fetch('data/test.json');
  eq([r.ok, r.status], [true, 200]);
  eq((await r.json()).b[2], 'x');
  let err = null;
  try { await fetch('data/nope.json'); } catch (e) { err = e; }
  ok(err instanceof TypeError, 'missing file rejects with TypeError');
  const r2 = await fetch('data/test.json');
  const reader = r2.body.getReader();
  const a = await reader.read(), b = await reader.read();
  eq([a.done, a.value.length, b.done], [false, 27, true]);
});
test('Blob, object URLs, FileReader, data URLs', async () => {
  const blob = new Blob(['ab', new Uint8Array([99]), new Blob(['d'])], { type: 'Text/Plain' });
  eq([blob.size, blob.type], [4, 'text/plain']);
  eq(await blob.text(), 'abcd');
  eq(await blob.slice(1, 3).text(), 'bc');
  const url = URL.createObjectURL(blob);
  ok(url.startsWith('blob:'));
  eq((await xhr(url)).x.responseText, 'abcd');
  URL.revokeObjectURL(url);
  eq((await xhr(url)).ev, 'error', 'revoked');
  const fr = new FileReader();
  const text = await new Promise((res) => { fr.onload = () => res(fr.result); fr.readAsText(blob); });
  eq(text, 'abcd');
  eq(await (await fetch('data:text/plain;base64,aGk=')).text(), 'hi');
  eq(await (await fetch('data:,a%20b')).text(), 'a b');
});
runAfterLoad();
