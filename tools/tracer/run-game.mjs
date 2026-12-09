#!/usr/bin/env node
// Runs one RPG Maker MV/MZ game in headless Chromium with the API tracer, plays it with a
// scripted bot (keyboard, fake gamepad, mouse, plus forced scenes/battle/save for coverage)
// and writes trace.json, requests.json, console.log and screenshots to the output folder.
//
//   node run-game.mjs --game <game dir> --name <codename> [--mode nwjs|browser] [--minutes 5] [--out <dir>] [--headed] [--webgl2]
// WebGL2 is disabled unless --webgl2: the PS4 (Piglet, GLES2) can only offer WebGL1, and PIXI 5 /
// Effekseer take a different code path when WebGL2 exists.
//
// The game folder is only read. Files the game writes (saves, config) go to <out>/fs-overlay/.
import http from 'node:http';
import fs from 'node:fs';
import fsp from 'node:fs/promises';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { chromium } from 'playwright';

const HERE = path.dirname(fileURLToPath(import.meta.url));
const argv = process.argv.slice(2);
const opt = (n, d) => { const i = argv.indexOf('--' + n); return i >= 0 ? argv[i + 1] : d; };
const flag = (n) => argv.includes('--' + n);
const GAME = path.resolve(opt('game', ''));
const NAME = opt('name', path.basename(GAME));
const MODE = opt('mode', 'nwjs');
const MINUTES = parseFloat(opt('minutes', '5'));
const WORK = process.env.MVMZ_WORK || path.join(HERE, '..', '..', '..', 'mvmz-research'); // games/ + out/, outside the repo
const OUT = path.resolve(opt('out', path.join(WORK, 'out')), `${NAME}-${MODE}`);
if (!opt('game')) { console.error('usage: run-game.mjs --game <dir> --name <codename> [--mode nwjs|browser] [--minutes 5]'); process.exit(2); }
if (!/^[A-Za-z0-9_.-]+$/.test(NAME)) { console.error('codename must be [A-Za-z0-9_.-]'); process.exit(2); }

// ---------------------------------------------------------------- locate the web root
let webRoot = '';
if (fs.existsSync(path.join(GAME, 'www', 'index.html'))) webRoot = 'www';
else if (!fs.existsSync(path.join(GAME, 'index.html'))) { console.error('no index.html or www/index.html in', GAME); process.exit(2); }
const WEB = path.join(GAME, webRoot);
const OVERLAY = path.join(OUT, 'fs-overlay');
await fsp.rm(OUT, { recursive: true, force: true }); // OUT is always <out>/<codename>-<mode>, created by us
await fsp.mkdir(path.join(OUT, 'shots'), { recursive: true });
await fsp.mkdir(OVERLAY, { recursive: true });
const logLines = [];
const log = (...a) => { const s = `[${((Date.now() - T0) / 1000).toFixed(1)}s] ` + a.join(' '); logLines.push(s); console.log(s); };
const T0 = Date.now();

// ---------------------------------------------------------------- case-insensitive lookup cache
// Games made on Windows often reference files with the wrong case. Record it: the PS4 runtime
// needs the same fallback mkxp-z needed.
const dirCache = new Map();
function ciResolve(base, rel) {
  let cur = base;
  for (const seg of rel.split('/').filter(Boolean)) {
    let ents = dirCache.get(cur);
    if (!ents) { try { ents = fs.readdirSync(cur); } catch { return null; } dirCache.set(cur, ents); }
    const hit = ents.find((e) => e === seg) || ents.find((e) => e.toLowerCase() === seg.toLowerCase());
    if (!hit) return null;
    cur = path.join(cur, hit);
  }
  return cur;
}
const inside = (base, p) => p === base || p.startsWith(base + path.sep);

// ---------------------------------------------------------------- virtual fs for the NW.js shim
const deleted = new Set();
function vpath(p) {
  if (typeof p !== 'string' || !(p === '/game' || p.startsWith('/game/'))) return null;
  const rel = path.posix.normalize(p.slice('/game'.length)).replace(/^\/+/, '');
  if (rel.split('/').includes('..')) return null;
  const o = path.join(OVERLAY, rel), g = path.join(GAME, rel);
  if (!inside(OVERLAY, o) || !inside(GAME, g)) return null;
  return { rel, o, g };
}
function existing(v) {
  if (deleted.has(v.rel)) return null;
  if (fs.existsSync(v.o)) return v.o;
  if (fs.existsSync(v.g)) return v.g;
  return null;
}
const fsStats = {};
function fsOp(req) {
  const v = vpath(req.path);
  const k = req.op + (v ? '' : ' (outside /game)');
  fsStats[k] = (fsStats[k] || 0) + 1;
  if (!v) return { err: 'ENOENT' };
  const ensureDir = (f) => fs.mkdirSync(path.dirname(f), { recursive: true });
  switch (req.op) {
    case 'exists': return { result: !!existing(v) };
    case 'read': { const f = existing(v); if (!f || fs.statSync(f).isDirectory()) return { err: 'ENOENT' }; return { b64: fs.readFileSync(f).toString('base64') }; }
    case 'stat': { const f = existing(v); if (!f) return { err: 'ENOENT' }; const s = fs.statSync(f); return { size: s.size, mtimeMs: s.mtimeMs, isFile: s.isFile(), isDir: s.isDirectory() }; }
    case 'readdir': {
      const names = new Set();
      for (const d of [v.g, v.o]) { try { for (const n of fs.readdirSync(d)) if (!deleted.has(path.posix.join(v.rel, n))) names.add(n); } catch {} }
      if (!names.size && !existing(v)) return { err: 'ENOENT' };
      return { result: [...names].sort() };
    }
    case 'write': case 'append': {
      ensureDir(v.o);
      if (req.op === 'append' && !fs.existsSync(v.o) && existing(v)) fs.copyFileSync(existing(v), v.o);
      (req.op === 'write' ? fs.writeFileSync : fs.appendFileSync)(v.o, Buffer.from(req.b64 || '', 'base64'));
      deleted.delete(v.rel); return { ok: true };
    }
    case 'mkdir': {
      if (existing(v) && !req.recursive) return { err: 'EEXIST' };
      fs.mkdirSync(v.o, { recursive: true }); deleted.delete(v.rel); return { ok: true };
    }
    case 'unlink': case 'rmdir': {
      const f = existing(v); if (!f) return { err: 'ENOENT' };
      if (f === v.o) fs.rmSync(v.o, { recursive: req.op === 'rmdir', force: true });
      if (fs.existsSync(v.g)) deleted.add(v.rel); // never touch the game folder: hide instead
      return { ok: true };
    }
    case 'rename': case 'copy': {
      const to = vpath(req.to); if (!to) return { err: 'EACCES' };
      const f = existing(v); if (!f) return { err: 'ENOENT' };
      ensureDir(to.o); fs.copyFileSync(f, to.o); deleted.delete(to.rel);
      if (req.op === 'rename') { if (f === v.o) fs.rmSync(v.o, { force: true }); if (fs.existsSync(v.g)) deleted.add(v.rel); }
      return { ok: true };
    }
  }
  return { err: 'ENOSYS' };
}

// ---------------------------------------------------------------- http server
const MIME = { '.html': 'text/html', '.js': 'text/javascript', '.json': 'application/json', '.png': 'image/png', '.jpg': 'image/jpeg',
  '.ogg': 'audio/ogg', '.m4a': 'audio/mp4', '.webm': 'video/webm', '.mp4': 'video/mp4', '.css': 'text/css', '.ttf': 'font/ttf',
  '.otf': 'font/otf', '.woff': 'font/woff', '.woff2': 'font/woff2', '.wasm': 'application/wasm', '.svg': 'image/svg+xml', '.gif': 'image/gif' };
const reqStats = {}; // "status ext dir" -> count
const caseMismatch = new Map();
const notFound = new Map();
function statKey(status, rel) {
  const ext = path.posix.extname(rel) || '(noext)';
  const dir = rel.split('/').slice(0, -1).slice(0, 2).join('/');
  return `${status} ${dir}/*${ext}`;
}
const server = http.createServer(async (req, res) => {
  try {
    const u = new URL(req.url, 'http://x');
    if (u.pathname === '/__fs' && req.method === 'POST') {
      let body = ''; for await (const c of req) body += c;
      const r = fsOp(JSON.parse(body));
      res.writeHead(200, { 'Content-Type': 'application/json', 'Cache-Control': 'no-store' }); res.end(JSON.stringify(r)); return;
    }
    let rel = decodeURIComponent(u.pathname).replace(/^\/+/, '');
    if (rel === '') rel = 'index.html';
    let f = path.join(WEB, rel);
    if (!inside(WEB, f)) { res.writeHead(403); res.end(); return; }
    let status = 200;
    if (!fs.existsSync(f) || fs.statSync(f).isDirectory()) {
      const ci = ciResolve(WEB, rel);
      if (ci && fs.statSync(ci).isFile()) { caseMismatch.set(rel, path.relative(WEB, ci)); f = ci; }
      else { status = 404; notFound.set(rel, (notFound.get(rel) || 0) + 1); }
    }
    reqStats[statKey(status, rel)] = (reqStats[statKey(status, rel)] || 0) + 1;
    if (status === 404) { res.writeHead(404); res.end(); return; }
    const data = await fsp.readFile(f);
    res.writeHead(200, { 'Content-Type': MIME[path.extname(f).toLowerCase()] || 'application/octet-stream', 'Cache-Control': 'no-store' });
    res.end(data);
  } catch (e) { res.writeHead(500); res.end(String(e)); }
});
await new Promise((r) => server.listen(0, '127.0.0.1', r));
const PORT = server.address().port;
log(`game=${GAME} webRoot='${webRoot}' mode=${MODE} port=${PORT}`);

// ---------------------------------------------------------------- asset lists for forced coverage
const listDir = (d, re) => { try { return fs.readdirSync(path.join(WEB, d)).filter((n) => re.test(n)).sort(); } catch { return []; } };
const stripExt = (n) => n.replace(/\.[^.]+$/, '').replace(/_$/, '');
const assets = {
  se: listDir('audio/se', /\.(ogg|rpgmvo|ogg_)$/i).map(stripExt),
  me: listDir('audio/me', /\.(ogg|rpgmvo|ogg_)$/i).map(stripExt),
  bgs: listDir('audio/bgs', /\.(ogg|rpgmvo|ogg_)$/i).map(stripExt),
  pictures: listDir('img/pictures', /\.(png|rpgmvp|png_)$/i).map(stripExt),
  movies: listDir('movies', /\.(webm|mp4)$/i),
};
// First animation whose files exist (a game may keep entries whose images it never ships and never
// plays; showing one of those halts MV on "Failed to load").
assets.animationId = (() => {
  let list; try { list = JSON.parse(fs.readFileSync(path.join(WEB, 'data/Animations.json'), 'utf8')); } catch { return 0; }
  const has = (dir, n, exts) => exts.some((e) => fs.existsSync(path.join(WEB, dir, n + e)));
  for (const a of list) {
    if (!a) continue;
    if ('effectName' in a && a.effectName) { if (has('effects', a.effectName, ['.efkefc', ''])) return a.id; continue; }
    const names = [a.animation1Name, a.animation2Name].filter(Boolean);
    if (names.length && names.every((n) => has('img/animations', n, ['.png', '.rpgmvp', '.png_']))) return a.id;
  }
  return 0;
})();

// ---------------------------------------------------------------- browser
const browser = await chromium.launch({
  headless: !flag('headed'),
  args: ['--enable-unsafe-swiftshader', '--use-angle=swiftshader', '--ignore-gpu-blocklist', '--autoplay-policy=no-user-gesture-required',
    '--disable-background-timer-throttling', '--disable-renderer-backgrounding', '--disable-backgrounding-occluded-windows',
    ...(flag('webgl2') ? [] : ['--disable-webgl2'])],
});
const context = await browser.newContext({ viewport: { width: 1280, height: 720 } });
const page = await context.newPage();
const consoleLines = [];
page.on('console', (m) => { if (consoleLines.length < 5000) consoleLines.push(`[${m.type()}] ${m.text()}`); });
page.on('pageerror', (e) => { consoleLines.push(`[pageerror] ${e.stack || e.message}`); log('pageerror:', (e.message || '').slice(0, 200)); });
page.on('crash', () => log('PAGE CRASHED'));
await page.addInitScript({ content: `Object.defineProperty(globalThis,'__TRACE_CFG',{value:Object.freeze(${JSON.stringify({ nwjs: MODE === 'nwjs', webRoot })}),enumerable:false});` });
for (const f of ['tracer.js', 'nwjs-shim.js', 'bot.js']) await page.addInitScript({ path: path.join(HERE, 'inject', f) });

const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
const state = () => page.evaluate(() => window.__bot ? window.__bot.state() : {}).catch(() => ({}));
let haltLogged = false;
const setPhase = async (p) => {
  const st = await state();
  if (st.halted && !haltLogged) { haltLogged = true; log('GAME HALTED (error screen) before phase', p + ':', st.halted); }
  return page.evaluate((p) => window.__trace && window.__trace.setPhase(p), p).catch(() => {});
};
// Run game code (not quiet: whatever it triggers is traced). Code is a string evaluated in page scope
// so MZ's global class declarations (not window properties) resolve.
const run = (code) => page.evaluate((c) => { try { return (0, eval)(c); } catch (e) { return 'ERR ' + e.message; } }, code).catch((e) => 'EVALERR ' + e.message);
// Wait until the current scene has started (MZ's Scene_Map builds its windows only after the map
// loads; SceneManager.goto/push before that calls stop() on a half-built scene and throws).
const settle = async (ms = 10000) => {
  const st = await state();
  if (st.halted && !haltLogged) { haltLogged = true; log('GAME HALTED (error screen):', st.halted); }
  const end = Date.now() + ms;
  while (Date.now() < end) {
    const r = await run('(() => { const s = SceneManager._scene; return !!s && !SceneManager.isSceneChanging() && (typeof s.isActive !== "function" || s.isActive()); })()');
    if (r === true) {
      // a forced scene change must not leave a pending message/choice behind (MV rebuilds
      // Window_ChoiceList with the old choices before it has contents and throws)
      const m = await run('(() => { if (typeof $gameMessage === "undefined" || !$gameMessage || !$gameMessage.isBusy()) return "ok"; $gameMessage.clear(); return "cleared"; })()');
      if (m !== 'ok') log('settle: message', m);
      return true;
    }
    await sleep(200);
  }
  log('settle: timeout', JSON.stringify(await state())); return false;
};
async function shot(n) { try { await page.screenshot({ path: path.join(OUT, 'shots', n + '.png') }); } catch (e) { log('screenshot failed', n, e.message); } }
async function dump() {
  try {
    const d = await page.evaluate(() => window.__trace.dump());
    d.server = { reqStats, notFound: Object.fromEntries(notFound), caseMismatch: Object.fromEntries(caseMismatch), fsStats };
    d.meta = { name: NAME, mode: MODE, webRoot, minutes: MINUTES, webgl2: flag('webgl2'), state: await state(), elapsedS: (Date.now() - T0) / 1000 };
    await fsp.writeFile(path.join(OUT, 'trace.json'), JSON.stringify(d));
    if (d.shaders.length) await fsp.writeFile(path.join(OUT, 'shaders.txt'), d.shaders.map((s, i) => `// ===== shader #${i}\n${s}`).join('\n\n'));
  } catch (e) { log('dump failed:', e.message); }
}

// ---------------------------------------------------------------- input helpers
const KEYS = ['ArrowUp', 'ArrowDown', 'ArrowLeft', 'ArrowRight'];
const rnd = (n) => Math.floor(Math.random() * n);
async function key(k, ms = 80) { await page.keyboard.down(k); await sleep(ms); await page.keyboard.up(k); }
// standard mapping: 0 Cross(ok) 1 Circle(cancel) 2 Square(shift) 3 Triangle(menu) 4 L1 5 R1 12-15 dpad
async function padBtn(i, ms = 90) { await page.evaluate((i) => __bot.button(i, 1), i); await sleep(ms); await page.evaluate((i) => __bot.button(i, 0), i); }
async function until(fn, ms) { const end = Date.now() + ms; while (Date.now() < end) { if (await fn()) return true; await sleep(500); } return false; }
const budget = (s) => s * 1000 * (MINUTES / 5); // phase lengths are written for a 5-minute run

async function walk(seconds, usePad) {
  const end = Date.now() + budget(seconds);
  while (Date.now() < end) {
    const d = rnd(4);
    const hold = 250 + rnd(1200);
    if (usePad) {
      if (rnd(3) === 0) { await page.evaluate(([a, v]) => __bot.axis(a, v), [d < 2 ? 1 : 0, d % 2 ? 1 : -1]); await sleep(hold); await page.evaluate(() => { __bot.axis(0, 0); __bot.axis(1, 0); }); }
      else { await page.evaluate((b) => __bot.button(b, 1), [12, 13, 14, 15][d]); await sleep(hold); await page.evaluate((b) => __bot.button(b, 0), [12, 13, 14, 15][d]); }
      if (rnd(3) === 0) await padBtn(0);
      if (rnd(10) === 0) await padBtn(1);
    } else {
      if (rnd(5) === 0) await page.keyboard.down('Shift');
      await key(KEYS[d], hold);
      await page.keyboard.up('Shift');
      if (rnd(3) === 0) await key(rnd(2) ? 'Enter' : 'z');
      if (rnd(10) === 0) await key('x');
    }
  }
}

// ---------------------------------------------------------------- the play script
let dumpTimer;
try {
  await page.goto(`http://127.0.0.1:${PORT}/index.html`, { waitUntil: 'load', timeout: 120000 });
  dumpTimer = setInterval(dump, 30000);
  await until(async () => { const s = await state(); return s.scene && s.scene !== 'Scene_Boot'; }, 90000);
  log('booted:', JSON.stringify(await state()));
  await sleep(3000); await shot('01-title');

  await setPhase('title');
  const onMap = async () => (await state()).scene === 'Scene_Map';
  for (let i = 0; i < 10 && !(await onMap()); i++) { await key('Enter'); await sleep(2000); }
  if (!(await onMap())) {
    log('title: not on map after Enter presses, forcing a new game');
    await run('DataManager.setupNewGame(); SceneManager.goto(Scene_Map); "ok"');
    await until(onMap, 15000);
  }
  log('title done:', JSON.stringify(await state())); await shot('02-map');

  await setPhase('map-keyboard'); await walk(55, false); await shot('03-map-kb');
  await setPhase('map-gamepad'); await page.evaluate(() => __bot.setPad(true)); await walk(40, true);
  await padBtn(3); await sleep(1500); await shot('04-menu-pad');
  for (let i = 0; i < 6; i++) { await padBtn([12, 13, 0, 1][rnd(4)]); await sleep(400); }
  await padBtn(1); await padBtn(1); await sleep(800); await page.evaluate(() => __bot.setPad(false));

  await setPhase('menu-keyboard');
  for (let r = 0; r < 3; r++) {
    await key('Escape'); await sleep(1200);
    for (let i = 0; i < 8; i++) { await key(['ArrowDown', 'ArrowUp', 'Enter', 'PageDown', 'PageUp'][rnd(5)]); await sleep(350); }
    for (let i = 0; i < 4; i++) { await key('Escape'); await sleep(400); }
  }
  await shot('05-menu-kb');

  await setPhase('mouse-touch');
  for (let i = 0; i < 12; i++) { await page.mouse.click(100 + rnd(1080), 80 + rnd(560)); await sleep(500); }
  await page.mouse.wheel(0, 120); await page.mouse.click(640, 360, { button: 'right' }); await sleep(500);

  if (flag('probe')) { for (let i = 0; i < 6; i++) { log('probe', JSON.stringify(await state())); await sleep(1000); } throw new Error('probe stop'); }
  await setPhase('effects');
  const eff = [
    '$gameScreen.startTint([68,-34,-34,0], 30)', '$gameScreen.startFlash([255,255,255,170], 30)', '$gameScreen.startShake(5,5,30)',
    '$gameScreen.changeWeather("rain", 5, 0)', '$gameScreen.changeWeather("storm", 9, 0)', '$gameScreen.changeWeather("snow", 5, 0)',
    '$gameScreen.startZoom(408, 312, 2, 30)',
    '$gamePlayer.requestBalloon ? $gamePlayer.requestBalloon(1) : $gameTemp.requestBalloon($gamePlayer, 1)',
  ];
  if (assets.animationId) eff.push(`Utils.RPGMAKER_NAME === "MZ" ? $gameTemp.requestAnimation([$gamePlayer], ${assets.animationId}) : $gamePlayer.requestAnimation(${assets.animationId})`);
  else log('effects: no animation with all files present, skipped');
  if (assets.pictures.length) eff.push(`$gameScreen.showPicture(1, ${JSON.stringify(assets.pictures[0])}, 0, 100, 100, 100, 100, 255, 1)`, '$gameScreen.rotatePicture(1, 5)');
  for (const c of eff) { const r = await run(c + '; "ok"'); if (r !== 'ok') log('effect', c, '->', r); await sleep(1200); }
  await shot('06-effects');
  await run('$gameScreen.changeWeather("none",0,0); $gameScreen.startZoom(0,0,1,1); $gameScreen.erasePicture(1); $gameScreen.startTint([0,0,0,0],1); "ok"');
  // a message with escape codes, then a choice
  await run('$gameMessage.add("Test \\\\C[2]colour\\\\C[0] \\\\I[5] icon \\\\{big\\\\} \\\\V[1] あいう漢字"); "ok"');
  await sleep(1500); await shot('07-message'); await key('Enter'); await sleep(800);
  await run('$gameMessage.setChoices(["Yes","No"], 0, 1); "ok"'); await sleep(1200); await key('ArrowDown'); await key('Enter'); await sleep(800);
  // never leave a pending message/choice behind: later scenes would build their message window with it
  { const r = await run('var b = $gameMessage.isBusy(); $gameMessage.clear(); b ? "was busy" : "ok"'); if (r !== 'ok') log('message: cleared', r); }

  await setPhase('audio');
  const se = assets.se[0], me = assets.me[0], bgs = assets.bgs[0];
  if (se) await run(`AudioManager.playSe({name:${JSON.stringify(se)},volume:90,pitch:150,pan:-50}); "ok"`);
  if (bgs) await run(`AudioManager.playBgs({name:${JSON.stringify(bgs)},volume:60,pitch:100,pan:0}); "ok"`);
  await sleep(1500);
  if (me) await run(`AudioManager.playMe({name:${JSON.stringify(me)},volume:90,pitch:100,pan:0}); "ok"`);
  await sleep(2500); await run('AudioManager.fadeOutBgs && AudioManager.fadeOutBgs(1); "ok"');

  await setPhase('scenes');
  for (const sc of ['Scene_Item', 'Scene_Skill', 'Scene_Equip', 'Scene_Status', 'Scene_Options', 'Scene_Save', 'Scene_Load', 'Scene_GameEnd', 'Scene_Shop', 'Scene_Name']) {
    const prep = sc === 'Scene_Shop' ? 'SceneManager.prepareNextScene([[0,1,0,0],[1,1,0,0],[2,1,0,0]], false);'
      : sc === 'Scene_Name' ? 'SceneManager.prepareNextScene($gameParty.leader() ? $gameParty.leader().actorId() : 1, 8);' : '';
    await settle();
    const r = await run(`if (typeof ${sc} === 'undefined') 'missing'; else { SceneManager.push(${sc}); ${prep} 'ok'; }`);
    await sleep(1500);
    for (let i = 0; i < 4; i++) { await key(['ArrowDown', 'ArrowRight', 'Enter', 'ArrowUp'][i]); await sleep(300); }
    await shot('08-' + sc);
    for (let i = 0; i < 4 && (await state()).scene !== 'Scene_Map'; i++) { await key('Escape'); await sleep(600); }
    if ((await state()).scene !== 'Scene_Map') { await settle(); await run('SceneManager.goto(Scene_Map); "ok"'); }
    await sleep(800);
    if (r !== 'ok') log('scene', sc, '->', r);
  }

  await setPhase('save-load'); await settle();
  const sv = await run(`(async () => { $gameSystem.onBeforeSave(); const r = DataManager.saveGame(1); const ok = (r && r.then) ? await r.then(() => true, (e) => 'reject ' + e) : r; return 'save=' + ok; })()`);
  log('save:', sv); await sleep(1500); await settle();
  const ld = await run(`(async () => { const r = DataManager.loadGame(1); const ok = (r && r.then) ? await r.then(() => true, (e) => 'reject ' + e) : r; if (ok === true) { $gameSystem.onAfterLoad(); SceneManager.goto(Scene_Map); } return 'load=' + ok; })()`);
  log('load:', ld); await sleep(3000); await shot('09-after-load');

  await setPhase('battle'); await settle();
  const b = await run(`(() => { let id = 0; for (let i = 1; i < $dataTroops.length; i++) if ($dataTroops[i] && $dataTroops[i].members.length) { id = i; break; } if (!id) return 'no troop'; BattleManager.setup(id, true, true); SceneManager.push(Scene_Battle); return 'ok troop ' + id; })()`);
  log('battle:', b);
  const bEnd = Date.now() + budget(45);
  let usePad = false;
  while (Date.now() < bEnd && (await state()).scene === 'Scene_Battle') {
    if (usePad) await padBtn(0); else await key('Enter');
    await sleep(350);
    if (rnd(15) === 0) { usePad = !usePad; await page.evaluate((on) => __bot.setPad(on), usePad); }
  }
  await shot('10-battle');
  if ((await state()).scene === 'Scene_Battle') await settle(), await run('BattleManager.processEscape ? (BattleManager._escaped = true, BattleManager.endBattle(1)) : 0; SceneManager.goto(Scene_Map); "ok"');
  await page.evaluate(() => __bot.setPad(false)); await sleep(2000);

  if (assets.movies.length) {
    await setPhase('video');
    const m = JSON.stringify('movies/' + assets.movies[0]);
    log('video:', await run(`(typeof Video !== 'undefined' && Video.play) ? (Video.play(${m}), 'mz') : (Graphics.playVideo(${m}), 'mv')`));
    await sleep(5000); await shot('11-video'); await key('Enter');
  }

  await setPhase('misc');
  for (const k of ['F2', 'F3', 'F4', 'F2', 'F3', 'F4']) { await key(k); await sleep(700); }
  await page.setViewportSize({ width: 960, height: 540 }); await sleep(1000);
  await page.setViewportSize({ width: 1920, height: 1080 }); await sleep(1000);
  await page.setViewportSize({ width: 1280, height: 720 }); await sleep(1000);
  await page.evaluate(() => { document.dispatchEvent(new Event('visibilitychange')); window.dispatchEvent(new Event('blur')); window.dispatchEvent(new Event('focus')); });
  await setPhase('map-idle'); await walk(15, false); await shot('12-end');
} catch (e) {
  log('driver error:', e.stack || e.message);
} finally {
  clearInterval(dumpTimer);
  await dump();
  await fsp.writeFile(path.join(OUT, 'console.log'), consoleLines.join('\n'));
  await fsp.writeFile(path.join(OUT, 'driver.log'), logLines.join('\n'));
  await browser.close();
  server.close();
  log('done ->', OUT);
}
