#!/usr/bin/env node
// Merges trace.json files (run-game.mjs) and *-scan.json files (scan.mjs) into a Markdown
// checklist: docs/API-INVENTORY.md.
//   node report.mjs [--out <dir with runs>] [--doc <markdown file>] [--games <labels.json>]
// labels.json (optional): { "<codename>": "short public label, e.g. MV 1.6 sample" }
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const HERE = path.dirname(fileURLToPath(import.meta.url));
const argv = process.argv.slice(2);
const opt = (n, d) => { const i = argv.indexOf('--' + n); return i >= 0 ? argv[i + 1] : d; };
const WORK = process.env.MVMZ_WORK || path.join(HERE, '..', '..', '..', 'mvmz-research'); // games/ + out/, outside the repo
const OUT = path.resolve(opt('out', path.join(WORK, 'out')));
const DOC = path.resolve(opt('doc', path.join(HERE, '..', '..', 'docs', 'API-INVENTORY.md')));
const LABELS = opt('games') ? JSON.parse(fs.readFileSync(opt('games'), 'utf8')) : {};

// ---------------------------------------------------------------- load
const runs = [];
for (const d of fs.readdirSync(OUT, { withFileTypes: true })) {
  const f = path.join(OUT, d.name, 'trace.json');
  if (d.isDirectory() && fs.existsSync(f)) runs.push({ dir: d.name, ...JSON.parse(fs.readFileSync(f, 'utf8')) });
}
const scans = {};
for (const f of fs.readdirSync(OUT)) if (f.endsWith('-scan.json')) { const s = JSON.parse(fs.readFileSync(path.join(OUT, f), 'utf8')); scans[s.name] = s; }
if (!runs.length) { console.error('no runs in', OUT); process.exit(1); }
const runId = (r) => `${r.meta.name}/${r.meta.mode}`;
const games = [...new Set(runs.map((r) => r.meta.name))].sort();
const label = (g) => LABELS[g] || g;
// Compact "who used it": `all`, else codenames; a game counts whole when every mode it ran in used it.
const modesOf = new Map(); for (const r of runs) modesOf.set(r.meta.name, (modesOf.get(r.meta.name) || new Set()).add(r.meta.mode));
function usedBy(ids) {
  const per = new Map();
  for (const id of ids) { const [g, m] = id.split('/'); per.set(g, (per.get(g) || new Set()).add(m)); }
  const full = (g) => per.get(g).size === modesOf.get(g).size;
  if (per.size === games.length && games.every(full)) return 'all';
  return [...per.keys()].sort().map((g) => full(g) ? g : g + '/' + [...per.get(g)].join('+')).join(', ');
}
const browserGlobals = new Set(runs.flatMap((r) => r.info.globalNames || []));

// ---------------------------------------------------------------- caller categories
function cat(file) {
  if (file === '(no script frame)') return 'harness';
  if (/^js\/(rpg_[a-z]+|rmmz_[a-z]+|main)\.js$/.test(file)) return 'core';
  let m = /^js\/libs\/(.+)\.js$/.exec(file); if (m) return /pixi/i.test(m[1]) ? 'pixi(' + m[1] + ')' : 'lib:' + m[1];
  m = /^js\/plugins\/(.+)\.js$/.exec(file); if (m) return 'plugin:' + m[1];
  return file;
}

// ---------------------------------------------------------------- areas
function ifaceOf(key) {
  const k = key.replace(/^(new |global |missing )/, '');
  return k.split(/[.\s(]/)[0];
}
function areaOf(key) {
  if (key.startsWith('node:') || key.startsWith('new node:')) return 'NW.js / Node shim';
  if (key.startsWith('missing ')) return 'Feature probes (property looked up but absent)';
  if (key.startsWith('tracer:')) return 'Tracer self-diagnostics';
  const k = key.replace(/^(new |global )/, '');
  const i = ifaceOf(key);
  if (key.startsWith('js:') || /^(Intl|WebAssembly|SharedArrayBuffer|Atomics)$/.test(i)) return 'JS engine (Intl, locale, WebAssembly)';
  if (/^(WebGL|ANGLE_|OES_|EXT_|WEBGL_|KHR_)/.test(i)) return 'WebGL';
  if (/^(CanvasRenderingContext2D|CanvasGradient|CanvasPattern|TextMetrics|ImageData|Path2D|OffscreenCanvas|ImageBitmap|HTMLCanvasElement)$/.test(i)) return 'Canvas element + Canvas 2D';
  if (/^(HTMLMediaElement|HTMLAudioElement|HTMLVideoElement|HTMLSourceElement|Audio|TextTrack|MediaError|TimeRanges|VideoPlaybackQuality)$/.test(i)) return 'Media elements';
  if (/Audio|^(GainNode|StereoPannerNode|PannerNode|BiquadFilterNode|OscillatorNode|ConvolverNode|DynamicsCompressorNode|AnalyserNode|ChannelMergerNode|ChannelSplitterNode|DelayNode|WaveShaperNode|MediaElementAudioSourceNode|ScriptProcessorNode|ConstantSourceNode)$/.test(i)) return 'Web Audio';
  if (/^(XMLHttpRequest|XMLHttpRequestEventTarget|XMLHttpRequestUpload|ProgressEvent|Response|Request|Headers|Blob|File|FileReader|URL|URLSearchParams|TextDecoder|TextEncoder|HTMLImageElement|Image|AbortController|AbortSignal|ReadableStream)$/.test(i) || /^Window\.(fetch|atob|btoa|createImageBitmap)/.test(k)) return 'Loading (XHR, fetch, Image, Blob, URL, text codecs)';
  if (/^(Storage|IDB\w*|CacheStorage)$/.test(i) || /^Window\.(localStorage|sessionStorage|indexedDB)/.test(k)) return 'Storage';
  if (/^(KeyboardEvent|MouseEvent|TouchEvent|Touch|TouchList|PointerEvent|WheelEvent|Gamepad|GamepadButton|GamepadEvent|GamepadHapticActuator|InputEvent|UIEvent|FocusEvent|CompositionEvent|DragEvent)$/.test(i) || /getGamepads/.test(k)) return 'Input';
  if (/^(FontFace|FontFaceSet|FontFaceSetLoadEvent)$/.test(i) || /^Document\.fonts/.test(k)) return 'Fonts';
  if (/^(Window|Performance|PerformanceEntry|Navigator|Screen|ScreenOrientation|Location|History|VisualViewport|MediaQueryList|Crypto|console)$/.test(i)) return 'Window, timing, navigator';
  return 'DOM (document, elements, events, CSS)';
}
const AREA_ORDER = ['Window, timing, navigator', 'DOM (document, elements, events, CSS)', 'Canvas element + Canvas 2D', 'WebGL', 'Web Audio', 'Media elements',
  'Loading (XHR, fetch, Image, Blob, URL, text codecs)', 'Storage', 'Input', 'Fonts', 'NW.js / Node shim', 'JS engine (Intl, locale, WebAssembly)',
  'Feature probes (property looked up but absent)', 'Tracer self-diagnostics'];

// ---------------------------------------------------------------- merge entries
const merged = new Map(); // key -> {games:Map(game->n), sigs:Map, cats:Map, phases:Set, ov}
for (const r of runs) {
  for (const [key, e] of Object.entries(r.entries)) {
    const fileCats = Object.keys(e.files).map(cat);
    const realCats = fileCats.filter((c) => c !== 'harness');
    if (!realCats.length && !Object.keys(e.origins).length) continue; // only the test harness touched it
    let m = merged.get(key);
    if (!m) { m = { games: new Map(), sigs: new Map(), cats: new Map(), phases: new Set(), ov: 0, n: 0 }; merged.set(key, m); }
    m.n += e.n; m.ov += e.sigOverflow || 0;
    m.games.set(runId(r), (m.games.get(runId(r)) || 0) + e.n);
    for (const [s, c] of Object.entries(e.sigs)) m.sigs.set(s, (m.sigs.get(s) || 0) + c);
    for (const [f, c] of Object.entries(e.files)) { const k = cat(f); if (k !== 'harness') m.cats.set(k, (m.cats.get(k) || 0) + c); }
    for (const [f, c] of Object.entries(e.origins)) { const k = 'via ' + cat(f); m.cats.set(k, (m.cats.get(k) || 0) + c); }
    for (const p of e.phases) m.phases.add(p);
  }
}

// ---------------------------------------------------------------- markdown helpers
const esc = (s) => String(s).replace(/\|/g, '\\|').replace(/`/g, "'").replace(/\n/g, ' ');
const top = (map, n) => [...map.entries()].sort((a, b) => b[1] - a[1]).slice(0, n);
const fmtN = (n) => n >= 1e6 ? (n / 1e6).toFixed(1) + 'M' : n >= 1e4 ? Math.round(n / 1e3) + 'k' : String(n);
const L = [];
const P = (...a) => L.push(...a);
const now = new Date().toISOString().slice(0, 10);
const ua = runs[0].info.ua || '';

P('# API inventory: what RPG Maker MV/MZ games actually use', '',
  `Generated ${now} by \`tracer/report.mjs\` from ${runs.length} traced run(s) of ${games.length} game(s) in headless Chromium (${esc(ua.replace(/^.*HeadlessChrome\//, 'Chromium '))}),`,
  'plus a static scan of each game folder. **Measured, not guessed:** every entry below was called/read at least once',
  'by game, engine or library code (calls made only by the test harness are filtered out).', '',
  'How to read an entry: `- [ ] Interface.member` — **n** calls in total — games that used it (`all`, or codenames; `game/mode` when only one mode did) — top argument signatures —',
  'who called it directly (`core` = rpg_*/rmmz_* scripts, `pixi(...)`, `lib:x`, `plugin:x`) and `via` = first non-library',
  'frame further up the stack. `[get]`/`[set]` are attribute reads/writes; `new X` is a constructor call;',
  '`global X [get]` means code referenced the global name `X`. The checkboxes are our implementation checklist.', '');

// games table
P('## Test runs', '', '| codename | game | mode | engine | PIXI | plugins on | minutes | phases reached | page errors |', '|---|---|---|---|---|---|---|---|---|');
for (const r of runs.sort((a, b) => runId(a).localeCompare(runId(b)))) {
  const s = scans[r.meta.name] || {};
  const pl = Array.isArray(s.plugins) ? `${s.plugins.filter((p) => p.status).length}/${s.plugins.length}` : '?';
  P(`| ${r.meta.name} | ${esc(label(r.meta.name))} | ${r.meta.mode} | ${s.engine || '?'} ${s.engineVersion || ''} | ${s.pixi || r.meta.state?.pixi || '?'} | ${pl} | ${r.meta.minutes} | ${Object.keys(r.frames).join(', ')} | ${r.pageErrors.length} |`);
}
P('', 'Modes: `nwjs` = our fake NW.js environment (require/process/nw present), which is what the PS4 runtime will be;',
  '`browser` = plain browser (games fall back to localStorage, WebAudio-only paths, etc.).', '');

// summary counts
P('## Summary per area', '', '| area | interfaces | members/keys |', '|---|---|---|');
const byArea = new Map();
for (const [k, m] of merged) { const a = areaOf(k); if (!byArea.has(a)) byArea.set(a, new Map()); const i = ifaceOf(k); const am = byArea.get(a); if (!am.has(i)) am.set(i, []); am.get(i).push([k, m]); }
for (const a of AREA_ORDER) if (byArea.has(a)) P(`| ${a} | ${byArea.get(a).size} | ${[...byArea.get(a).values()].reduce((s, l) => s + l.length, 0)} |`);
P('');

// areas
let secNo = 1;
for (const a of AREA_ORDER) {
  if (!byArea.has(a)) continue;
  P(`## ${secNo++}. ${a}`, '');
  for (const [iface, list] of [...byArea.get(a).entries()].sort((x, y) => x[0].localeCompare(y[0]))) {
    P(`### ${iface}`, '');
    for (const [k, m] of list.sort((x, y) => x[0].localeCompare(y[0]))) {
      const runsUsed = usedBy(m.games.keys());
      const sigs = top(m.sigs, 8).filter(([s]) => s !== '').map(([s, c]) => `\`${esc(s.slice(0, 140))}\`×${fmtN(c)}`).join(', ');
      const cats = top(m.cats, 6).map(([c]) => c).join(', ');
      P(`- [ ] \`${esc(k)}\` — **${fmtN(m.n)}** — ${runsUsed}${sigs ? ' — ' + sigs + (m.sigs.size > 8 || m.ov ? ` (+${m.sigs.size - 8 > 0 ? m.sigs.size - 8 : 0}${m.ov ? '/' + m.ov + ' overflow' : ''} more)` : '') : ''}${cats ? ' — by ' + cats : ''}`);
    }
    P('');
  }
}

// per-frame load
P(`## ${secNo++}. Per-frame load (input for the Phase 1 performance gate)`, '',
  'Averages per frame (max in brackets), per run and phase. `px up` = texture pixels uploaded per frame.', '',
  '| run | phase | frames | ms/frame (SwiftShader) | GL calls | draws | tex uploads | px up | buffer bytes | 2D calls | fillText | XHR |', '|---|---|---|---|---|---|---|---|---|---|---|---|');
for (const r of runs) {
  for (const [ph, f] of Object.entries(r.frames)) {
    if (!f.frames) continue;
    const av = (k) => `${fmtN(Math.round(f.sum[k] / f.frames))} [${fmtN(f.max[k])}]`;
    P(`| ${r.meta.name}/${r.meta.mode} | ${ph} | ${f.frames} | ${(f.dtSum / Math.max(1, f.frames - 1)).toFixed(1)} | ${av('glCalls')} | ${av('draws')} | ${av('texUploads')} | ${av('texUploadPx')} | ${av('bufBytes')} | ${av('ctx2dCalls')} | ${av('fillText')} | ${av('xhr')} |`);
  }
}
P('');

// requests
P(`## ${secNo++}. Files requested over HTTP (status, folder, extension)`, '');
for (const r of runs) {
  P(`**${r.meta.name}/${r.meta.mode}:** ` + Object.entries(r.server.reqStats).sort().map(([k, v]) => `\`${esc(k)}\`×${v}`).join(', '));
  const nf = Object.keys(r.server.notFound); if (nf.length) P('', `- 404s (${nf.length}): ` + nf.slice(0, 20).map((x) => '`' + esc(x) + '`').join(', '));
  const cm = Object.entries(r.server.caseMismatch); if (cm.length) P(`- wrong-case paths that only work on case-insensitive file systems (${cm.length}): ` + cm.slice(0, 10).map(([a, b]) => '`' + esc(a) + '`→`' + esc(b) + '`').join(', '));
  if (Object.keys(r.server.fsStats).length) P(`- NW.js fs operations: ${Object.entries(r.server.fsStats).map(([k, v]) => k + '×' + v).join(', ')}`);
  P('');
}

// shaders
P(`## ${secNo++}. GLSL shaders`, '', 'Unique shader sources per run are saved next to each trace (`shaders.txt`); they must compile with the PS4 runtime shader compiler.', '');
for (const r of runs) P(`- ${r.meta.name}/${r.meta.mode}: ${r.shaders.length} unique sources`);
P('');

// page errors
P(`## ${secNo++}. Errors seen by the page during tracing`, '');
for (const r of runs) {
  if (!r.pageErrors.length) { P(`- ${r.meta.name}/${r.meta.mode}: none`); continue; }
  P(`- ${r.meta.name}/${r.meta.mode}:`);
  for (const e of r.pageErrors.slice(0, 15)) P(`  - [${e.phase}] ${esc(e.msg.slice(0, 200))} ${e.src ? '(' + esc(e.src) + ')' : ''}`);
}
P('');

// static scan
P(`## ${secNo++}. Static scan (code paths a short play session may not reach)`, '');
for (const g of games) {
  const s = scans[g]; if (!s) { P(`### ${esc(label(g))}`, '', 'no scan', ''); continue; }
  P(`### ${g} — ${esc(label(g))}: ${s.engine || '?'} ${s.engineVersion || ''}, PIXI ${s.pixi || '?'}`, '');
  P(`- JS bytes: ${Object.entries(s.jsBytes).map(([k, v]) => `${k} ${fmtN(v)}`).join(', ')}`);
  P(`- libs: ${s.libs.map((l) => `${l.file}${l.version ? ' v' + l.version : ''} (${fmtN(l.bytes)})`).join(', ') || 'none'}`);
  P(`- WebAssembly: ${s.wasm.map((w) => `${w.file} (${fmtN(w.bytes)})`).join(', ') || 'no .wasm files'}${s.embeddedWasm.length ? '; base64-embedded in ' + s.embeddedWasm.join(', ') : ''}`);
  if (Array.isArray(s.plugins)) P(`- plugins (${s.plugins.filter((p) => p.status).length} on / ${s.plugins.length}): ${s.plugins.filter((p) => p.status).map((p) => p.name).join(', ')}`);
  P(`- encryption: ${JSON.stringify(s.encryption)}; package.json: ${s.packageJson ? esc(JSON.stringify({ main: s.packageJson.main, window: s.packageJson.window, 'chromium-args': s.packageJson['chromium-args'], 'js-flags': s.packageJson['js-flags'] })) : 'none'}`);
  if (s.system) P(`- System.json: ${esc(JSON.stringify(s.system))}`);
  if (s.fontsCss.length) P(`- @font-face: ${s.fontsCss.map((f) => `${f.file}: ${f.faces.join('/')} ← ${f.srcs.join(', ')}`).join('; ')}`);
  P(`- assets: ${Object.entries(s.assets).sort((a, b) => b[1].bytes - a[1].bytes).slice(0, 25).map(([k, v]) => `${k} ${v.files} (${fmtN(v.bytes)}B)`).join(', ')}`);
  const declared = new Set(s.declared || []);
  for (const [k, hits] of Object.entries(s.hits)) {
    let list = Object.entries(hits);
    if (k === 'typeof X' || k === 'window.X') list = list.filter(([tok]) => !declared.has(tok) || browserGlobals.has(tok)).map(([tok, h]) => [tok + (browserGlobals.has(tok) ? '' : ' ✗'), h]);
    if (k === 'new X()') list = list.filter(([tok]) => browserGlobals.has(tok));
    if (!list.length) continue;
    list.sort((a, b) => b[1].n - a[1].n);
    P(`- **${k}**: ` + list.slice(0, 60).map(([tok, h]) => `\`${esc(tok)}\`×${h.n} (${Object.keys(h.where).slice(0, 4).map((w) => w.replace(/^plugin:/, 'p:')).join(',')}${Object.keys(h.where).length > 4 ? ',…' : ''})`).join(', ') + (list.length > 60 ? ` … +${list.length - 60}` : ''));
  }
  P('');
}
P('In `typeof X` / `window.X`: ✗ = the name is not a browser global in our Chromium (a feature probe or an NW.js/Node name).', '');

fs.mkdirSync(path.dirname(DOC), { recursive: true });
fs.writeFileSync(DOC, L.join('\n') + '\n');
console.log(`wrote ${DOC}: ${merged.size} keys from ${runs.length} runs`);
