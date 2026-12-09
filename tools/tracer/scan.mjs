#!/usr/bin/env node
// Static scan of an RPG Maker MV/MZ game folder (read-only): engine/PIXI versions, libraries,
// WebAssembly, plugin list, JS size per category, asset types, and regex hits for APIs that a
// short play session may not reach (require(), process.*, nw.*, window/typeof feature probes,
// Intl/locale, workers, external URLs ...).
//   node scan.mjs --game <dir> --name <codename> [--out <dir>]
// Never prints the encryption key or plugin parameters.
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const HERE = path.dirname(fileURLToPath(import.meta.url));
const argv = process.argv.slice(2);
const opt = (n, d) => { const i = argv.indexOf('--' + n); return i >= 0 ? argv[i + 1] : d; };
const GAME = path.resolve(opt('game', ''));
const NAME = opt('name', path.basename(GAME));
const WORK = process.env.MVMZ_WORK || path.join(HERE, '..', '..', '..', 'mvmz-research'); // games/ + out/, outside the repo
const OUTDIR = path.resolve(opt('out', path.join(WORK, 'out')));
if (!opt('game') || !/^[A-Za-z0-9_.-]+$/.test(NAME)) { console.error('usage: scan.mjs --game <dir> --name <codename>'); process.exit(2); }
const webRoot = fs.existsSync(path.join(GAME, 'www', 'index.html')) ? 'www' : '';
const WEB = path.join(GAME, webRoot);

function walk(dir, out = []) {
  let ents; try { ents = fs.readdirSync(dir, { withFileTypes: true }); } catch { return out; }
  for (const e of ents) {
    const p = path.join(dir, e.name);
    if (e.isSymbolicLink()) continue;
    if (e.isDirectory()) walk(p, out); else if (e.isFile()) out.push(p);
  }
  return out;
}
const rel = (p) => path.relative(WEB, p).split(path.sep).join('/');
const files = walk(WEB);
const read = (p) => { try { return fs.readFileSync(p, 'utf8'); } catch { return ''; } };

// ---------------------------------------------------------------- engine, libs
const res = { name: NAME, webRoot, engine: null, engineVersion: null, pixi: null, libs: [], wasm: [], embeddedWasm: [], plugins: null,
  jsBytes: {}, assets: {}, encryption: {}, packageJson: null, indexScripts: [], hits: {}, fontsCss: [] };
const coreMV = path.join(WEB, 'js', 'rpg_core.js'), coreMZ = path.join(WEB, 'js', 'rmmz_core.js');
if (fs.existsSync(coreMZ)) res.engine = 'MZ'; else if (fs.existsSync(coreMV)) res.engine = 'MV';
for (const f of [path.join(WEB, 'js', 'rpg_core.js'), path.join(WEB, 'js', 'rmmz_core.js'), path.join(WEB, 'js', 'rpg_managers.js'), path.join(WEB, 'js', 'rmmz_managers.js')]) {
  const s = read(f).slice(0, 400000);
  const m = /(?:rpg_core|rmmz_core)\.js v([\d.]+)/.exec(s) || /RPGMAKER_VERSION\s*=\s*["']([\d.]+)["']/.exec(s);
  if (m && !res.engineVersion) res.engineVersion = m[1];
}
const libDir = path.join(WEB, 'js', 'libs');
for (const f of files.filter((f) => f.startsWith(libDir + path.sep))) {
  const s = read(f).slice(0, 4000);
  const v = /(?:pixi\.js|PixiJS)\s*-?\s*v([\d.]+)/i.exec(s) || /\bv(\d+\.\d+\.\d+)\b/.exec(s);
  res.libs.push({ file: rel(f), bytes: fs.statSync(f).size, version: v ? v[1] : null });
  if (/pixi\.js$/i.test(f) && v) res.pixi = v[1];
}
if (!res.pixi) {
  for (const f of files.filter((f) => /pixi[^/]*\.js$/i.test(f))) { const m = /VERSION\s*[:=]\s*["']v?([\d.]+)["']/.exec(read(f)); if (m) { res.pixi = m[1]; break; } }
}
res.wasm = files.filter((f) => /\.wasm$/i.test(f)).map((f) => ({ file: rel(f), bytes: fs.statSync(f).size }));

// ---------------------------------------------------------------- plugins
try {
  const s = read(path.join(WEB, 'js', 'plugins.js'));
  const m = /\$plugins\s*=\s*(\[[\s\S]*\])\s*;?\s*$/.exec(s.trim());
  const list = JSON.parse(m[1]);
  res.plugins = list.map((p) => ({ name: p.name, status: !!p.status, file: fs.existsSync(path.join(WEB, 'js', 'plugins', p.name + '.js')) }));
} catch (e) { res.plugins = { error: 'could not parse js/plugins.js: ' + e.message }; }

// ---------------------------------------------------------------- package.json, index.html, System.json
for (const pj of [path.join(GAME, 'package.json'), path.join(WEB, 'package.json')]) {
  try { const j = JSON.parse(read(pj)); res.packageJson = { at: path.relative(GAME, pj), main: j.main, name: j.name, window: j.window, 'chromium-args': j['chromium-args'], 'js-flags': j['js-flags'], 'node-remote': j['node-remote'] }; break; } catch {}
}
res.indexScripts = [...read(path.join(WEB, 'index.html')).matchAll(/<script[^>]*src=["']([^"']+)["']/gi)].map((m) => m[1]);
try {
  const sys = JSON.parse(read(path.join(WEB, 'data', 'System.json')));
  res.encryption = { hasEncryptedImages: !!sys.hasEncryptedImages, hasEncryptedAudio: !!sys.hasEncryptedAudio, hasKey: !!sys.encryptionKey };
  res.system = { locale: sys.locale || null, screenWidth: sys.advanced?.screenWidth || null, screenHeight: sys.advanced?.screenHeight || null,
    uiAreaWidth: sys.advanced?.uiAreaWidth || null, fallbackFonts: sys.advanced?.fallbackFonts || null, mainFontFilename: sys.advanced?.mainFontFilename || null,
    numberFontFilename: sys.advanced?.numberFontFilename || null, fontSize: sys.advanced?.fontSize || null, windowOpacity: sys.windowOpacity ?? sys.advanced?.windowOpacity ?? null };
} catch {}

// ---------------------------------------------------------------- assets + JS sizes
for (const f of files) {
  const r = rel(f); const segs = r.split('/');
  const top = segs.length > 2 ? segs.slice(0, 2).join('/') : segs.length > 1 ? segs[0] : '(root)';
  const ext = (path.extname(f) || '(noext)').toLowerCase();
  const k = `${top}/*${ext}`;
  const st = fs.statSync(f).size;
  if (!Object.hasOwn(res.assets, k)) res.assets[k] = { files: 0, bytes: 0 };
  res.assets[k].files++; res.assets[k].bytes += st;
  if (ext === '.js') {
    const cat = /^js\/(rpg_|rmmz_|main\.js)/.test(r) ? 'core' : r.startsWith('js/libs/') ? 'libs' : r.startsWith('js/plugins/') ? 'plugins' : 'other';
    res.jsBytes[cat] = (res.jsBytes[cat] || 0) + st;
  }
  if (ext === '.css') { const s = read(f); if (/@font-face/.test(s)) res.fontsCss.push({ file: r, faces: [...s.matchAll(/font-family:\s*([^;]+);/g)].map((m) => m[1].trim()), srcs: [...s.matchAll(/url\(([^)]+)\)/g)].map((m) => m[1].replace(/["']/g, '')) }); }
}

// ---------------------------------------------------------------- API regex hits
const PATTERNS = {
  'require()': /\brequire\(\s*["']([^"']+)["']\s*\)/g,
  'process.*': /\bprocess\.([A-Za-z_$][\w$]*)/g,
  'nw.*': /\bnw\.([A-Za-z_$][\w$]*(?:\.[A-Za-z_$][\w$]*)?)/g,
  'global.*': /(?<![\w$.])global\.([A-Za-z_$][\w$]*)/g,
  'typeof X': /\btypeof\s+([A-Za-z_$][\w$]*)(?!\s*\.)/g,
  'window.X': /\bwindow\.([A-Za-z_$][\w$]*)/g,
  'navigator.X': /\bnavigator\.([A-Za-z_$][\w$]*)/g,
  'document.X': /\bdocument\.([A-Za-z_$][\w$]*)/g,
  'new X()': /\bnew\s+([A-Z][\w$]*)\s*\(/g,
  'Intl / locale': /\b(Intl\.[A-Za-z]+|localeCompare|toLocale(?:Upper|Lower)?(?:Date|Time)?(?:Case)?String|\.normalize\()/g,
  'WebAssembly': /\bWebAssembly\.([A-Za-z]+)/g,
  'workers / threads': /\b(Worker|SharedWorker|SharedArrayBuffer|Atomics|OffscreenCanvas|createImageBitmap|requestIdleCallback)\b/g,
  'eval / Function': /\b(eval\s*\(|new\s+Function\s*\(|Function\s*\(\s*["'])/g,
  'storage': /\b(localStorage|sessionStorage|indexedDB|localforage)\b/g,
  'network': /\b(fetch\s*\(|XMLHttpRequest|WebSocket|EventSource|navigator\.sendBeacon)\b|["'](https?:\/\/[^"'\s]{3,60})/g,
  'media': /\b(playVideo|Video\.play|\.webm|\.mp4|\.m4a|canPlayType|MediaSource|captureStream)\b/g,
  'fonts': /\b(FontFace|document\.fonts|@font-face|loadFont|FontManager)\b/g,
  'input': /\b(getGamepads|gamepadconnected|ontouchstart|touchstart|pointerdown|pointermove|wheel|keydown|compositionstart|requestPointerLock)\b/g,
  'window mgmt': /\b(requestFullscreen|webkitRequestFullscreen|mozRequestFullScreen|msRequestFullscreen|exitFullscreen|window\.close|App\.quit|process\.exit|resizeTo|moveTo)\b/g,
  'modern syntax': /(\?\.(?![\d])|\?\?=?|\(\?<[=!]|\b\d+n\b|#[a-z_]\w*\s*[=;(])/g,
  'WebGL direct': /\b(getContext\(\s*["'](?:webgl2?|experimental-webgl)["']|gl\.[a-z][A-Za-z0-9]+\()/g,
};
const jsFiles = files.filter((f) => /\.(js|mjs)$/i.test(f));
for (const f of jsFiles) {
  const r = rel(f);
  const cat = /^js\/(rpg_|rmmz_|main\.js)/.test(r) ? 'core' : r.startsWith('js/libs/') ? 'lib:' + path.basename(r) : r.startsWith('js/plugins/') ? 'plugin:' + path.basename(r, '.js') : 'other:' + r;
  const s = read(f);
  if (/AGFzbQ/.test(s)) res.embeddedWasm.push(r);
  for (const [k, re] of Object.entries(PATTERNS)) {
    re.lastIndex = 0;
    let m;
    while ((m = re.exec(s))) {
      const tok = (m[1] || m[2] || m[0]).slice(0, 80);
      const h = (res.hits[k] ||= Object.create(null));
      const e = (h[tok] ||= { n: 0, where: Object.create(null) });
      e.n++; e.where[cat] = (e.where[cat] || 0) + 1;
    }
  }
}
// names the game's own JS declares (to tell feature probes from the game's own globals)
const declared = new Set();
for (const f of jsFiles) for (const m of read(f).matchAll(/(?:\b(?:var|let|const|function|class)\s+|\bwindow\.|^)([A-Za-z_$][\w$]*)\s*(?==|\(|\{|extends|;|,)/gm)) declared.add(m[1]);
res.declared = [...declared];
fs.mkdirSync(OUTDIR, { recursive: true });
const outFile = path.join(OUTDIR, NAME + '-scan.json');
fs.writeFileSync(outFile, JSON.stringify(res, null, 1));
const nPl = Array.isArray(res.plugins) ? `${res.plugins.filter((p) => p.status).length}/${res.plugins.length} plugins on` : 'plugins: ?';
console.log(`${NAME}: ${res.engine || '?'} ${res.engineVersion || '?'}, PIXI ${res.pixi || '?'}, ${nPl}, wasm ${res.wasm.length}+${res.embeddedWasm.length} embedded, JS ${JSON.stringify(res.jsBytes)} -> ${outFile}`);
