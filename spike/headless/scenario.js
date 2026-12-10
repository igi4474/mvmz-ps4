// Headless spike scenario, the same for MV and MZ. Drives the game through key events on
// `document` (as a keyboard would) and reports per-phase counters; the C side reports frame times.
//   boot -> title (idle) -> new game -> map (walk + confirm) -> menu -> battle -> done
(() => {
  'use strict';
  const G = globalThis, H = G.__host, S = G.__stats;
  const KEY = { ok: 13, cancel: 27, left: 37, up: 38, right: 39, down: 40 };
  let rng = 12345;
  const rnd = (n) => { rng = (rng * 1103515245 + 12345) & 0x7fffffff; return rng % n; };
  const held = new Map();   // keyCode -> frame to release
  function key(code, frames) {
    if (!held.has(code)) G.__dispatch(G.document, { type: 'keydown', keyCode: code, key: '', ctrlKey: false, altKey: false, shiftKey: false, metaKey: false, repeat: false });
    held.set(code, frame + (frames || 3));
  }
  function releaseKeys() {
    for (const [code, until] of held) if (frame >= until) {
      held.delete(code);
      G.__dispatch(G.document, { type: 'keyup', keyCode: code, key: '' });
    }
  }

  // ------------------------------------------------------------ update / render split
  // Game logic updates per frame and their cost, and the cost of rendering (scene graph to GL
  // calls). MV: SceneManager.updateMain loops updateScene over the accumulated time, then
  // renderScene. MZ: SceneManager.update runs updateMain (-> updateScene) determineRepeatNumber
  // times, then Graphics._onTick calls Graphics._app.render. Wrapped once the title is up (all
  // plugins loaded), so the wrappers sit outside every plugin alias.
  S.updates = 0; S.updateMs = 0; S.renderMs = 0;
  function timed(owner, key, field, count) {
    const f = owner && owner[key];
    if (typeof f !== 'function' || f.__split) return;
    const w = function () {
      const t0 = H.realNow();
      try { return f.apply(this, arguments); }
      finally { S[field] += H.realNow() - t0; if (count) S.updates++; }
    };
    w.__split = true;
    owner[key] = w;
  }
  function hookSplit() {
    if (!G.SceneManager || !SceneManager._scene) return;
    timed(SceneManager, 'updateScene', 'updateMs', true);
    if (Graphics._app) timed(Graphics._app, 'render', 'renderMs', false);       // MZ
    else timed(SceneManager, 'renderScene', 'renderMs', false);                   // MV
  }

  // ------------------------------------------------------------ phase bookkeeping
  let phase = 'boot', phaseStart = 0, frame = 0, snap = Object.assign({}, S);
  const summary = [];
  function setPhase(name) {
    const n = Math.max(1, frame - phaseStart);
    const d = {}; for (const k in S) d[k] = S[k] - snap[k];
    H.log(`COUNTERS ${phase.padEnd(14)} frames ${String(frame - phaseStart).padStart(5)}  per frame: gl ${(d.gl / n).toFixed(0)}, draws ${(d.draws / n).toFixed(1)},`
      + ` upload ${(d.uploadPx / n / 1000).toFixed(0)}k px, 2d ${(d.c2d / n).toFixed(0)}`
      + (d.glMs !== undefined ? `, in GL ${(d.glMs / n).toFixed(2)} ms, GPU ${S.gpuMs < 0 ? 'n/a' : (d.gpuMs / n).toFixed(2) + ' ms'}, image decode ${(d.decodeMs / n).toFixed(2)} ms`
        + `, buffer re-allocs ${(d.reallocs / n).toFixed(1)} (${(d.reallocBytes / n / 1024).toFixed(0)} KB)` : '')
      + `; totals: xhr ${d.xhr}, images ${d.images}, scripts ${d.scripts}`);
    if (d.updates > 0)
      H.log(`SPLIT    ${phase.padEnd(14)} updates/frame ${(d.updates / n).toFixed(2)}, one update ${(d.updateMs / d.updates).toFixed(2)} ms,`
        + ` render ${(d.renderMs / n).toFixed(2)} ms/frame`);
    summary.push(phase);
    if (G.__profile) { __profile.stop(phase); if (PROFILED.includes(name)) __profile.start(); }
    phase = name; phaseStart = frame; snap = Object.assign({}, S);
    H.phase(name);
  }
  const sceneName = () => (G.SceneManager && SceneManager._scene ? SceneManager._scene.constructor.name : '');
  const active = (name) => sceneName() === name && SceneManager._scene.isActive() && !SceneManager.isSceneChanging();

  const PROFILED = ['title', 'map', 'menu', 'battle'];
  let halted = null;
  function hookErrors() {
    if (!G.Graphics || Graphics.__hooked) return;
    Graphics.__hooked = true;
    const orig = Graphics.printError;
    Graphics.printError = function (name, message, error) {
      halted = name + ': ' + message;
      H.log('GAME HALTED: ' + halted + (error && error.stack ? '\n' + error.stack : ''));
      return orig.apply(this, arguments);
    };
  }

  // ------------------------------------------------------------ steps
  const LIMIT = { boot: 3600, title: 300, newgame: 1800, map: 1200, menu: 300, menuOpen: 600, battleLoad: 1200, battle: 1800, back: 1200 };
  let step = 'boot';
  let stepStart = 0;
  const go = (s) => { step = s; stepStart = frame; };
  const age = () => frame - stepStart;
  let troopId = 0;

  function tick() {
    hookErrors();
    if (halted) { setPhase('halted'); H.exit(3); return 1; }
    releaseKeys();
    if (G.__profile) __profile.frame();
    switch (step) {
      case 'boot':
        if (active('Scene_Title')) { hookSplit(); setPhase('title'); go('title'); }
        else if (age() > LIMIT.boot) return fail('no title screen after ' + LIMIT.boot + ' frames (scene ' + sceneName() + ')');
        break;
      case 'title':
        if (age() >= LIMIT.title) { setPhase('newgame-load'); key(KEY.ok); go('newgame'); }
        break;
      case 'newgame':
        if (active('Scene_Map')) { setPhase('map'); go('map'); }
        else if (age() > LIMIT.newgame) return fail('no map after New Game (scene ' + sceneName() + ')');
        else if (age() % 30 === 15 && sceneName() === 'Scene_Title') key(KEY.ok);
        break;
      case 'map': {
        const a = age();
        if (a === 120) H.shot('map-early');
        if (a % 40 === 0) key([KEY.left, KEY.up, KEY.right, KEY.down][rnd(4)], 20 + rnd(15));
        if (a % 45 === 30) key(KEY.ok, 2);   // advance messages, talk to what is in front
        if (a >= LIMIT.map) {
          if ($gameMessage.isBusy() || $gameMap.isEventRunning()) { if (a % 10 === 0) key(KEY.ok, 2); if (a > LIMIT.map + 600) { $gameMessage.clear(); } break; }
          setPhase('menu-open'); go('menuOpen');
        }
        break;
      }
      case 'menuOpen':
        if (active('Scene_Menu')) { setPhase('menu'); go('menu'); }
        else if (age() % 20 === 1 && active('Scene_Map')) { $gameSystem.enableMenu(); SceneManager.push(Scene_Menu); }
        else if (age() > LIMIT.menuOpen) return fail('menu did not open (scene ' + sceneName() + ')');
        break;
      case 'menu':
        if (age() % 30 === 10) key(KEY.down, 2);
        if (age() >= LIMIT.menu) { setPhase('battle-load'); go('battleLoad'); startBattle(); }
        break;
      case 'battleLoad':
        if (active('Scene_Battle')) { setPhase('battle'); go('battle'); }
        else if (age() > LIMIT.battleLoad) return fail('battle did not start (scene ' + sceneName() + ')');
        break;
      case 'battle':
        if (age() === 240) H.shot('battle-mid');
        if (!active('Scene_Battle') && sceneName() !== 'Scene_Battle') { H.log('battle ended after ' + age() + ' frames'); return finish(); }
        if (age() % 12 === 0) key(KEY.ok, 2);
        if (age() >= LIMIT.battle) { H.log('battle still running after ' + LIMIT.battle + ' frames'); return finish(); }
        break;
    }
    frame++;
    return 0;
  }
  function startBattle() {
    troopId = $dataTroops.findIndex((t) => t && t.members && t.members.length > 0);
    H.log('battle: troop ' + troopId + ' (' + ($dataTroops[troopId] && $dataTroops[troopId].name) + ')');
    // leave the menu first, then push the battle from the map, as an encounter would
    SceneManager.goto(Scene_Map);
    BattleManager.setup(troopId, true, false);
    SceneManager.push(Scene_Battle);
  }
  function fail(msg) { H.log('SCENARIO FAILED: ' + msg); setPhase('failed'); H.exit(4); return 1; }
  function evidence() {
    try {
      return `map ${$gameMap.mapId()} player (${$gamePlayer.x},${$gamePlayer.y}) steps ${$gameParty.steps()} battles ${$gameSystem.battleCount()}`
        + ` wins ${$gameSystem.winCount()} gold ${$gameParty.gold()} Graphics.frameCount ${Graphics.frameCount}`;
    } catch (e) { return 'evidence unavailable: ' + e.message; }
  }
  function finish() { setPhase('done'); H.log('SCENARIO DONE: ' + summary.join(' -> ') + '; ' + evidence()); H.exit(0); return 1; }

  G.__loop.onAfterFrame = () => tick();
})();
