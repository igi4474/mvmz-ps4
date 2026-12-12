// Runs tools/bench/mz-bench.js in a browser (Playwright): the same scenario and frames as in our
// runtime, to compare JS engines (DESIGN 7, risk 1).
//
//   . tools/tracer/env.sh
//   node tools/bench/bench-chromium.mjs --game <game> [--browser chromium|webkit] [--jitless]
//        [--js-flags "..."] [--gl-time] [--headed] [--cfg '{"warm":300}']
//
// --jitless       Chromium: V8 with --jitless (interpreter only, Ignition). WebKit: JSC_useJIT=0.
// --gl-time       wraps every WebGL method in JS and adds up the time spent in them (the same split
//                 as MVMZ_GL_TIME=1 in our runtime; the wrapper itself costs a little).
// Prints the "BENCH {json}" line and exits 0, or 3 on a benchmark error.
import http from 'node:http';
import fs from 'node:fs';
import path from 'node:path';
import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';

const HERE = path.dirname(fileURLToPath(import.meta.url));
// Playwright is installed with the tracer
const require = createRequire(path.join(HERE, '..', 'tracer', 'package.json'));
const pw = require('playwright');

const argv = process.argv.slice(2);
const opt = (n, d) => { const i = argv.indexOf('--' + n); return i >= 0 ? argv[i + 1] : d; };
const flag = (n) => argv.includes('--' + n);
const GAME = path.resolve(opt('game', ''));
const BROWSER = opt('browser', 'chromium');
const WEB = fs.existsSync(path.join(GAME, 'www', 'index.html')) ? path.join(GAME, 'www') : GAME;
if (!fs.existsSync(path.join(WEB, 'index.html'))) { console.error('no index.html in', GAME); process.exit(2); }

const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.json': 'application/json', '.png': 'image/png',
  '.ogg': 'audio/ogg', '.m4a': 'audio/mp4', '.css': 'text/css', '.ttf': 'font/ttf', '.otf': 'font/otf',
  '.woff': 'font/woff', '.woff2': 'font/woff2', '.wasm': 'application/wasm', '.webm': 'video/webm' };
// The same Effekseer stand-in as our runtime (src/dom/boot.js, until the native one in Phase 5):
// effects load and end at once in every host, and no WebAssembly is needed (V8 --jitless has none).
const EFFEKSEER_STUB = `(() => {
  const handle = () => ({ exists: false, stop() {}, setLocation() {}, setRotation() {}, setScale() {}, setSpeed() {},
    setAllColor() {}, setTargetLocation() {}, setPaused() {}, setShown() {}, setMatrix() {}, setDynamicInput() {}, setRandomSeed() {} });
  const context = () => ({
    init() { return true; }, setRestorationOfStatesFlag() {}, update() {}, beginUpdate() {}, endUpdate() {}, updateHandle() {},
    draw() {}, beginDraw() {}, endDraw() {}, drawHandle() {}, setProjectionMatrix() {}, setCameraMatrix() {},
    setProjectionPerspective() {}, setProjectionOrthographic() {}, setCameraLookAt() {}, stopAll() {}, releaseEffect() {},
    loadEffect(path, scale, onload) { const e = { isLoaded: false }; setTimeout(() => { e.isLoaded = true; if (onload) onload(); }, 0); return e; },
    play() { return handle(); }, setResourceLoader() {}, getRestorationOfStatesFlag() { return false; },
  });
  window.effekseer = { initRuntime(path, onload) { setTimeout(() => onload && onload(), 0); }, createContext: context,
    releaseContext() {}, setImageCrossOrigin() {}, isMinimumRequirementMet: () => true };
})();`;
// V8 --jitless has no WebAssembly, and vorbisdecoder.js (Ogg in Wasm, which MZ uses only when the
// browser cannot play Ogg) touches it when it loads: our runtime's stand-in instead.
const VORBIS_STUB = `window.VorbisDecoder = class VorbisDecoder {
  constructor(context, decodeHandler, errorHandler) { this.errorHandler = errorHandler; }
  send() { if (this.errorHandler) setTimeout(this.errorHandler, 0); }
  destroy() {}
};`;
const server = http.createServer((req, res) => {
  const rel = decodeURIComponent(new URL(req.url, 'http://x').pathname).replace(/^\/+/, '') || 'index.html';
  if (/(^|\/)effekseer\.min\.js$/i.test(rel) && !flag('real-effekseer')) {
    res.writeHead(200, { 'Content-Type': 'text/javascript', 'Cache-Control': 'no-store' });
    res.end(EFFEKSEER_STUB);
    return;
  }
  if (/(^|\/)vorbisdecoder\.js$/i.test(rel) && flag('jitless') && BROWSER === 'chromium') {
    res.writeHead(200, { 'Content-Type': 'text/javascript', 'Cache-Control': 'no-store' });
    res.end(VORBIS_STUB);
    return;
  }
  const f = path.join(WEB, rel);
  if (!f.startsWith(WEB + path.sep) || !fs.existsSync(f) || fs.statSync(f).isDirectory()) { res.writeHead(404); res.end(); return; }
  res.writeHead(200, { 'Content-Type': MIME[path.extname(f).toLowerCase()] || 'application/octet-stream', 'Cache-Control': 'no-store' });
  fs.createReadStream(f).pipe(res);
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const PORT = server.address().port;

let browser;
if (BROWSER === 'webkit') {
  const env = { ...process.env };
  if (flag('jitless')) env.JSC_useJIT = '0';   // JSC: LLInt only (no Baseline/DFG/FTL), also no RegExp JIT
  // without sudo: ~/ps4/tools/webkit-libs/MiniBrowser runs the bundle with locally extracted libraries
  const wrapper = path.join(process.env.HOME || '', 'ps4', 'tools', 'webkit-libs', 'MiniBrowser');
  browser = await pw.webkit.launch({ headless: !flag('headed'), env, ...(fs.existsSync(wrapper) ? { executablePath: wrapper } : {}) });
} else {
  const jsFlags = [flag('jitless') ? '--jitless' : '', opt('js-flags', '')].filter(Boolean).join(' ');
  browser = await pw.chromium.launch({
    headless: !flag('headed'),
    args: ['--enable-unsafe-swiftshader', '--use-angle=swiftshader', '--ignore-gpu-blocklist',
      '--autoplay-policy=no-user-gesture-required', '--disable-background-timer-throttling',
      '--disable-renderer-backgrounding', '--disable-backgrounding-occluded-windows',
      ...(jsFlags ? ['--js-flags=' + jsFlags] : [])],
  });
}
const page = await (await browser.newContext({ viewport: { width: 1280, height: 720 } })).newPage();
page.on('console', (m) => { const t = m.text(); if (/^BENCH|error/i.test(t)) console.log(`[${m.type()}] ${t.slice(0, 300)}`); });
page.on('pageerror', (e) => console.log('[pageerror]', e.message));
page.on('crash', () => console.log('PAGE CRASHED'));

if (opt('cfg')) await page.addInitScript({ content: `globalThis.__BENCH_CFG = ${opt('cfg')};` });
if (flag('gl-time')) {
  await page.addInitScript({ content: `(() => {
    let ms = 0;
    for (const C of [globalThis.WebGLRenderingContext, globalThis.WebGL2RenderingContext]) {
      if (!C) continue;
      const p = C.prototype;
      for (const k of Object.getOwnPropertyNames(p)) {
        const d = Object.getOwnPropertyDescriptor(p, k);
        if (!d || typeof d.value !== 'function' || k === 'constructor') continue;
        const f = d.value;
        p[k] = function () { const t = performance.now(); try { return f.apply(this, arguments); } finally { ms += performance.now() - t; } };
      }
    }
    globalThis.__benchGlTime = () => ms;
  })();` });
}
const bench = fs.readFileSync(path.join(HERE, 'mz-bench.js'), 'utf8')
  .replace("const glTime = T && T.glTime ? T.glTime : () => 0;",
    "const glTime = T && T.glTime ? T.glTime : (globalThis.__benchGlTime || (() => 0));");
await page.addInitScript({ content: bench });

const t0 = Date.now();
await page.goto(`http://127.0.0.1:${PORT}/index.html`);
const limit = +opt('timeout', 600) * 1000;
let r = null;
while (Date.now() - t0 < limit) {
  r = await page.evaluate(() => globalThis.__benchResult || null).catch(() => null);
  if (r) break;
  await new Promise((s) => setTimeout(s, 500));
}
const ver = browser.version();
await browser.close();
server.close();
if (!r) { console.log('RESULT ' + JSON.stringify({ error: 'timeout', host: BROWSER })); process.exit(3); }
r.host = BROWSER + (flag('jitless') ? '-jitless' : '') + (opt('js-flags') ? ' ' + opt('js-flags') : '');
r.version = ver;
r.wallSec = (Date.now() - t0) / 1000;
console.log('RESULT ' + JSON.stringify(r));
process.exit(r.error ? 3 : 0);
