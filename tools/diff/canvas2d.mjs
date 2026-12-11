#!/usr/bin/env node
// Canvas 2D differential test: draws tests/diff/canvas2d/cases.js in mvmz and in headless
// Chromium (the browser MV/MZ games are made for), compares the pixels and measureText widths,
// and writes report.html (ours | Chromium | difference x4) to the output folder.
//
//   . tools/tracer/env.sh
//   node tools/diff/canvas2d.mjs --font <a .ttf/.otf/.woff, e.g. a game's fonts/mplus-1m-regular.ttf>
//        [--font2 <second family, for glyphs the first lacks>] [--mvmz build-pc/mvmz] [--out <dir>] [--only <regex>]
//
// The font is copied next to the cases for the run, never into the repo. Exit code 1 when a case
// is over its limits (LIMITS below).
import fs from 'node:fs';
import http from 'node:http';
import path from 'node:path';
import { spawnSync } from 'node:child_process';
import { createRequire } from 'node:module';
import { fileURLToPath } from 'node:url';

const HERE = path.dirname(fileURLToPath(import.meta.url));
const ROOT = path.resolve(HERE, '..', '..');
const { chromium } = createRequire(path.join(ROOT, 'tools/tracer/package.json'))('playwright');
const argv = process.argv.slice(2);
const opt = (n, d) => { const i = argv.indexOf('--' + n); return i >= 0 ? argv[i + 1] : d; };
const FONT = opt('font');
if (!FONT || !fs.existsSync(FONT)) { console.error('usage: canvas2d.mjs --font <file.ttf> [--mvmz build-pc/mvmz] [--out dir] [--only regex]'); process.exit(2); }
const MVMZ = path.resolve(opt('mvmz', path.join(ROOT, 'build-pc/mvmz')));
const WORK = process.env.MVMZ_WORK || path.join(ROOT, '..', 'mvmz-research');
const OUT = path.resolve(opt('out', path.join(WORK, 'out', 'diff-canvas2d')));
const ONLY = opt('only') ? new RegExp(opt('only')) : null;

// Pixels are compared premultiplied (getImageData's un-premultiplied colour of a nearly
// transparent pixel says nothing). Limits per kind: mean |difference| per channel (0-255), and the
// share of "bad" pixels, where some channel differs by more than BAD. Edge antialiasing is not
// one thing in Chromium either (analytic for convex paths, 4x4 supersampling or MSAA for others,
// GPU or CPU raster), so BAD sits above that variance; mvmz computes exact area coverage.
const BAD = 72;
const LIMITS = { shape: { mean: 1.0, bad: 0.01 }, text: { mean: 4.0, bad: 0.05 }, measurePx: 0.5 };

// ---------------------------------------------------------------- fixture
const FIX = path.join(OUT, 'fixture');
fs.rmSync(OUT, { recursive: true, force: true });
fs.mkdirSync(FIX, { recursive: true });
for (const f of fs.readdirSync(path.join(ROOT, 'tests/diff/canvas2d'))) fs.copyFileSync(path.join(ROOT, 'tests/diff/canvas2d', f), path.join(FIX, f));
fs.copyFileSync(FONT, path.join(FIX, 'font.ttf'));
const FONT2 = opt('font2');
if (FONT2) fs.copyFileSync(FONT2, path.join(FIX, 'font2.ttf'));
fs.writeFileSync(path.join(FIX, 'fonts.js'), `window.MVMZ_HAS_FONT2 = ${!!FONT2};\n`);

// ---------------------------------------------------------------- mvmz
const env = { ...process.env }; delete env.DISPLAY;
const run = spawnSync(MVMZ, ['--virtual-clock', '--frames', '600', FIX], { env, encoding: 'utf8', timeout: 120000 });
fs.writeFileSync(path.join(OUT, 'mvmz.log'), (run.stdout || '') + (run.stderr || ''));
const resFile = path.join(FIX, 'results-mvmz.json');
if (!fs.existsSync(resFile)) { console.error('mvmz wrote no results (see ' + path.join(OUT, 'mvmz.log') + ')'); process.exit(2); }
const ours = JSON.parse(fs.readFileSync(resFile, 'utf8'));
if (ours.error) { console.error('mvmz: ' + ours.error); process.exit(2); }

// ---------------------------------------------------------------- Chromium
const types = { '.html': 'text/html', '.js': 'text/javascript', '.json': 'application/json', '.ttf': 'font/ttf' };
const server = http.createServer((req, res) => {
  const p = path.join(FIX, decodeURIComponent(new URL(req.url, 'http://x').pathname));
  if (!p.startsWith(FIX) || !fs.existsSync(p) || fs.statSync(p).isDirectory()) { res.writeHead(404); res.end(); return; }
  res.writeHead(200, { 'Content-Type': types[path.extname(p)] || 'application/octet-stream' });
  fs.createReadStream(p).pipe(res);
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const browser = await chromium.launch({ headless: true, args: ['--enable-unsafe-swiftshader', '--use-angle=swiftshader', '--ignore-gpu-blocklist', '--font-render-hinting=none'] });
const page = await browser.newPage();
await page.goto(`http://127.0.0.1:${server.address().port}/index.html`);
const theirs = await page.evaluate(() => window.MVMZ_RESULTS);
if (theirs.error) { console.error('chromium: ' + theirs.error); process.exit(2); }
fs.writeFileSync(path.join(OUT, 'results-chromium.json'), JSON.stringify(theirs));

// ---------------------------------------------------------------- compare
const rows = [];
let failed = 0;
for (const a of ours.cases) {
  if (ONLY && !ONLY.test(a.name)) continue;
  const b = theirs.cases.find((x) => x.name === a.name);
  const A = Buffer.from(a.rgba, 'base64'), B = Buffer.from(b.rgba, 'base64');
  let sum = 0, bad = 0, max = 0;
  for (let i = 0; i < A.length; i += 4) {
    let m = 0;
    for (let k = 0; k < 4; k++) {
      const a = k < 3 ? A[i + k] * A[i + 3] / 255 : A[i + 3], b = k < 3 ? B[i + k] * B[i + 3] / 255 : B[i + 3];
      const d = Math.round(Math.abs(a - b));
      sum += d; if (d > m) m = d;
    }
    if (m > BAD) bad++;
    if (m > max) max = m;
  }
  // where things are: the box of solid pixels (alpha >= 128) must agree within 1 px
  const box = (P) => {
    let x0 = a.w, y0 = a.h, x1 = -1, y1 = -1;
    for (let i = 3, p = 0; i < P.length; i += 4, p++) if (P[i] >= 128) { const x = p % a.w, y = (p / a.w) | 0; if (x < x0) x0 = x; if (x > x1) x1 = x; if (y < y0) y0 = y; if (y > y1) y1 = y; }
    return [x0, y0, x1, y1];
  };
  const ba = box(A), bb = box(B), shift = Math.max(...ba.map((v, i) => Math.abs(v - bb[i])));
  const n = A.length / 4, mean = sum / A.length, badShare = bad / n, lim = LIMITS[a.kind];
  const ok = !a.error && !b.error && mean <= lim.mean && badShare <= lim.bad && shift <= 1;
  if (!ok) failed++;
  rows.push({ name: a.name, kind: a.kind, w: a.w, h: a.h, mean, bad: badShare, max, shift, ok, error: a.error || b.error, A: a.rgba, B: b.rgba });
}
const measures = ours.measure.map((m, i) => {
  const c = theirs.measure[i], d = m.width - c.width, ok = Math.abs(d) <= LIMITS.measurePx;
  if (!ok) failed++;
  return { ...m, chrome: c.width, diff: d, ok };
});

// ---------------------------------------------------------------- report (pictures made by Chromium)
const pics = await page.evaluate((rows) => rows.map((r) => {
  const scale = r.w * r.h < 20000 ? 3 : 2;
  const one = (b64) => {
    const raw = Uint8ClampedArray.from(atob(b64), (ch) => ch.charCodeAt(0));
    const c = document.createElement('canvas'); c.width = r.w; c.height = r.h;
    c.getContext('2d').putImageData(new ImageData(raw, r.w, r.h), 0, 0);
    return [c, raw];
  };
  const [ca, ra] = one(r.A), [cb, rb] = one(r.B);
  const dc = document.createElement('canvas'); dc.width = r.w; dc.height = r.h;
  const dd = new ImageData(r.w, r.h);
  for (let i = 0; i < ra.length; i += 4) {
    for (let k = 0; k < 3; k++) dd.data[i + k] = Math.min(255, Math.abs(ra[i + k] - rb[i + k]) * 4);
    dd.data[i + 3] = 255;
    const da = Math.abs(ra[i + 3] - rb[i + 3]) * 4; if (da > dd.data[i]) dd.data[i] = Math.min(255, da);
  }
  dc.getContext('2d').putImageData(dd, 0, 0);
  const sheet = document.createElement('canvas'); sheet.width = (r.w * 3 + 16) * scale; sheet.height = r.h * scale;
  const s = sheet.getContext('2d'); s.imageSmoothingEnabled = false;
  s.fillStyle = '#ccc'; for (let y = 0; y < sheet.height; y += 8) for (let x = (y / 8) % 2 * 8; x < sheet.width; x += 16) s.fillRect(x, y, 8, 8);
  [ca, cb, dc].forEach((c, i) => s.drawImage(c, i * (r.w + 8) * scale, 0, r.w * scale, r.h * scale));
  return sheet.toDataURL();
}), rows);
await browser.close();
server.close();

const esc = (s) => String(s).replace(/[&<>]/g, (c) => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;' })[c]);
const html = ['<!DOCTYPE html><meta charset="utf-8"><title>Canvas 2D: mvmz vs Chromium</title>',
  '<style>body{font:14px sans-serif;background:#fafafa}td,th{padding:4px 8px;text-align:left}.bad{color:#b00;font-weight:bold}img{image-rendering:pixelated;display:block;margin:4px 0 16px}</style>',
  `<h1>Canvas 2D: mvmz vs Chromium</h1><p>${failed ? `<span class=bad>${failed} over the limits</span>` : 'all within limits'}. Premultiplied; a bad pixel differs by more than ${BAD}. Limits: shapes mean ≤ ${LIMITS.shape.mean}, bad ≤ ${LIMITS.shape.bad * 100}%; text mean ≤ ${LIMITS.text.mean}, bad ≤ ${LIMITS.text.bad * 100}%; measureText ±${LIMITS.measurePx}px; solid-pixel box within 1 px. Each row: mvmz | Chromium | |difference| ×4.</p>`,
  '<h2>measureText</h2><table><tr><th>font</th><th>text</th><th>mvmz</th><th>Chromium</th><th>diff</th></tr>',
  ...measures.map((m) => `<tr class="${m.ok ? '' : 'bad'}"><td>${esc(m.font)}</td><td>${esc(m.text)}</td><td>${m.width.toFixed(2)}</td><td>${m.chrome.toFixed(2)}</td><td>${m.diff.toFixed(2)}</td></tr>`),
  '</table><h2>Cases</h2>',
  ...rows.map((r, i) => `<div class="${r.ok ? '' : 'bad'}">${esc(r.name)} (${r.kind}): mean ${r.mean.toFixed(2)}, bad ${(r.bad * 100).toFixed(2)}%, max ${r.max}, box shift ${r.shift}${r.error ? ', error: ' + esc(r.error) : ''}</div><img src="${pics[i]}">`)];
fs.writeFileSync(path.join(OUT, 'report.html'), html.join('\n'));
fs.mkdirSync(path.join(OUT, 'cases'));
rows.forEach((r, i) => fs.writeFileSync(path.join(OUT, 'cases', r.name + '.png'), Buffer.from(pics[i].split(',')[1], 'base64')));

for (const r of rows) console.log(`${r.ok ? '  ' : '! '}${r.name.padEnd(34)} ${r.kind.padEnd(5)} mean ${r.mean.toFixed(2).padStart(6)}  bad ${(r.bad * 100).toFixed(2).padStart(6)}%  max ${String(r.max).padStart(3)}  box ${r.shift}${r.error ? '  error: ' + r.error : ''}`);
for (const m of measures) console.log(`${m.ok ? '  ' : '! '}measure ${m.font.padEnd(24)} ${m.text.padEnd(18)} mvmz ${m.width.toFixed(2)}  chromium ${m.chrome.toFixed(2)}  (${m.diff >= 0 ? '+' : ''}${m.diff.toFixed(2)})`);
console.log(`${failed ? failed + ' over the limits' : 'all within limits'}; report: ${path.join(OUT, 'report.html')}`);
process.exit(failed ? 1 : 0);
