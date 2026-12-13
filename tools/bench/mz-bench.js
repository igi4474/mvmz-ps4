// Engine comparison benchmark for RPG Maker MZ and MV games (DESIGN 7, risk 1): the same scenario
// and the same frames in any host, timing each game update (SceneManager.updateMain) and each render
// (MZ: Graphics._app.render; MV: Graphics.render, called inside updateMain) with a real clock.
//
//   our runtime:  build-pc/mvmz --virtual-clock --test tools/bench/mz-bench.js <game>
//   Chromium:     node tools/bench/bench-chromium.mjs --game <game> [--js-flags "..."]
//
// Runs before the game's scripts. Determinism: Math.random is a seeded generator, reseeded at the
// start of each phase; every rendered frame has exactly one update whatever the engine's speed (MZ:
// SceneManager.determineRepeatNumber returns 1; MV: the accumulator holds one step and the clock
// does not advance inside updateMain), so the frame sequence does not depend on timing;
// inputs go through Input._currentState on fixed frames. Asset loading is asynchronous and may end
// on different frames per engine, so each phase waits for a condition, then warms up (JIT engines
// compile hot code), then measures a fixed number of frames. A checksum of the game state at the
// end of each phase shows whether two hosts really ran the same thing.
//
// Phases: map (start map, walking a square, messages answered), battle (troop 1, else the first
// troop with members; none: skipped; HP raised so it does not end, OK pressed every 10 frames).
// Result: one line "BENCH {json}" on the console.
(() => {
  'use strict';
  const T = globalThis.__mvmzTest;
  const realNow = T && T.realNow ? T.realNow : performance.now.bind(performance);
  // our runtime with MVMZ_GL_TIME=1: time inside WebGL methods, to split render into JS and GL
  const glTime = T && T.glTime ? T.glTime : () => 0;
  const P = Object.assign({ warm: 300, mapFrames: 600, battleFrames: 900, troop: 1 }, globalThis.__BENCH_CFG || {});

  // ---- seeded Math.random (mulberry32)
  let seed = 1;
  const rnd = () => {
    seed = (seed + 0x6d2b79f5) | 0;
    let t = seed;
    t = Math.imul(t ^ (t >>> 15), t | 1);
    t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
  Math.random = rnd;
  const reseed = (s) => { seed = s; };

  const out = (r) => {
    const line = 'BENCH ' + JSON.stringify(r);
    console.log(line);
    globalThis.__benchResult = r;
    if (T) T.exit(r.error ? 3 : 0);
  };

  // ---- per-frame state
  let frame = 0;            // updates since the hooks went in
  let upd = 0, ren = 0, rgl = 0, ugl = 0;   // ms of the current frame (r/u: in WebGL methods)
  let rec = null;           // {u: [], r: [], rgl: [], ugl: []} while measuring
  let tag = null;           // the bench phase of the frame being run: {name, measured} (warm-up: false)
  const held = {};          // input name -> frame it is released
  const press = (name, frames) => { held[name] = frame + (frames || 3); };

  const isMV = () => globalThis.Utils && Utils.RPGMAKER_NAME === 'MV';
  const scene = () => (SceneManager._scene ? SceneManager._scene.constructor.name : '');
  // MV has no Scene_Base.isStarted; SceneManager._sceneStarted says the same
  const started = () => (isMV() ? SceneManager._sceneStarted : SceneManager._scene.isStarted && SceneManager._scene.isStarted());
  const sceneReady = (name) => scene() === name && !SceneManager.isSceneChanging() && started() && ImageManager.isReady();

  // ---- phases: each step is [condition, action]; a step may also be a function run every frame
  const results = { host: T ? 'mvmz' : 'browser', phases: {} };
  let step = 0, stepFrame = 0;
  const steps = [];
  const wait = (cond, limit, what) => steps.push({ cond, limit: limit || 3000, what });
  const act = (fn) => steps.push({ cond: () => true, fn });
  const measure = (name, frames, driver, checksum) => {
    act(() => { reseed(1234); });
    steps.push({ loop: frames + P.warm, driver, name, checksum });
  };

  wait(() => sceneReady('Scene_Title'), 3000, 'title');
  act(() => {
    DataManager.setupNewGame();
    SceneManager.goto(Scene_Map);
  });
  wait(() => sceneReady('Scene_Map'), 3000, 'map');
  // answer the start map's autorun messages
  steps.push({ cond: () => !$gameMap.isEventRunning() && !$gameMessage.isBusy(), limit: 3000, what: 'map events',
    every: (f) => { if (f % 8 === 0) press('ok', 2); } });
  const dirs = ['right', 'down', 'left', 'up'];
  measure('map', P.mapFrames, (i) => {
    const d = dirs[Math.floor(i / 40) % 4];
    for (const k of dirs) if (k !== d && held[k]) held[k] = frame;   // released by applyInput
    held[d] = frame + 1;
    if (i % 8 === 0 && $gameMessage.isBusy()) press('ok', 2);
  }, () => [$gamePlayer.x, $gamePlayer.y, $gameMap.events().reduce((a, e) => a + e.x * 7 + e.y * 13, 0), Graphics.frameCount]);
  act(() => {
    // troop P.troop, else the first one with members (MV games may have none at 1)
    let troop = P.troop;
    const ok = (t) => $dataTroops[t] && $dataTroops[t].members && $dataTroops[t].members.length > 0;
    if (!ok(troop)) troop = $dataTroops.findIndex((t, i) => i > 0 && ok(i));
    results.troop = troop;
    if (troop < 1) {   // a game without battles (mv-coffin): the map phase is the result
      console.log('BENCHLOG no troop with members: battle skipped');
      results.ok = true;
      out(results);
      steps.length = 0;
      return;
    }
    console.log('BENCHLOG troop ' + troop);
    BattleManager.setup(troop, true, false);
    SceneManager.push(Scene_Battle);
  });
  wait(() => sceneReady('Scene_Battle'), 3000, 'battle');
  act(() => {
    for (const b of $gameTroop.members().concat($gameParty.members())) {
      b.addParam(0, 900000);
      b.setHp(b.mhp);
    }
  });
  measure('battle', P.battleFrames, (i) => { if (i % 10 === 0) press('ok', 2); },
    () => [$gameTroop.members().reduce((a, e) => a + e.hp, 0), $gameParty.members().reduce((a, e) => a + e.hp + e.mp, 0),
      BattleManager._phase, $gameTroop.turnCount()]);
  act(() => { results.ok = true; out(results); });

  const stats = (a) => {
    const s = a.slice().sort((x, y) => x - y);
    const sum = a.reduce((x, y) => x + y, 0);
    const q = (p) => s[Math.min(s.length - 1, Math.floor(p * s.length))];
    let at = 0;
    for (let i = 1; i < a.length; i++) if (a[i] > a[at]) at = i;
    return { n: a.length, mean: +(sum / a.length).toFixed(3), p50: +q(0.5).toFixed(3), p90: +q(0.9).toFixed(3), max: +s[s.length - 1].toFixed(3),
      maxAt: at };   // index of the longest frame in the measured frames (compare engines frame for frame)
  };

  // called at the start of every update (= every frame)
  let loopI = 0;
  const applyInput = () => {
    for (const k in held) {
      if (frame >= held[k]) { delete held[k]; Input._currentState[k] = false; } else Input._currentState[k] = true;
    }
  };
  const tick = () => {
    steps_tick();
    applyInput();
  };
  const steps_tick = () => {
    const s = steps[step];
    if (!s) return;
    if (s.loop) {
      if (loopI === P.warm) rec = { u: [], r: [], ugl: [], rgl: [] };
      s.driver(loopI);
      loopI++;
      tag = loopI <= s.loop ? { name: s.name, measured: rec !== null } : null;
      if (loopI === 1) console.log('BENCHLOG measuring ' + s.name + ' at frame ' + frame + ' (' + Math.round(realNow()) + ' ms)');
      if (loopI > s.loop) {
        results.phases[s.name] = { update: stats(rec.u), render: stats(rec.r), updateGl: stats(rec.ugl), renderGl: stats(rec.rgl),
          renderJs: stats(rec.r.map((v, k) => v - rec.rgl[k])), checksum: s.checksum().join(','), scene: scene() };
        console.log('BENCHPHASE ' + s.name + ' ' + JSON.stringify(results.phases[s.name]));
        rec = null;
        loopI = 0;
        step++;
        stepFrame = frame;
      }
      return;
    }
    tag = null;
    if (s.every) s.every(frame);
    if (s.cond()) {
      if (s.what) console.log('BENCHLOG ' + s.what + ' at frame ' + frame + ' (' + Math.round(realNow()) + ' ms)');
      if (s.fn) s.fn();
      step++;
      stepFrame = frame;
    } else if (frame - stepFrame > s.limit) {
      out({ error: 'stuck waiting for ' + s.what + ' (scene ' + scene() + ')', host: results.host });
      steps.length = 0;
    }
  };

  const hook = () => {
    if (!(globalThis.SceneManager && globalThis.Graphics && (isMV() ? Graphics._renderer : Graphics._app) && SceneManager._scene)) {
      setTimeout(hook, 10);
      return;
    }
    SceneManager.determineRepeatNumber = () => 1;
    const updateMain = SceneManager.updateMain;
    SceneManager.updateMain = function () {
      // the previous frame is complete here: record it
      if (rec && frame > 0) { rec.u.push(upd); rec.r.push(ren); rec.ugl.push(ugl); rec.rgl.push(rgl); }
      // headless hosts: each frame of a phase, warm-up included, to add the present (spike/fullframe.c)
      if (tag && T && typeof T.benchFrame === 'function') T.benchFrame(tag.name, upd, ren, tag.measured);
      upd = ren = ugl = rgl = 0;
      frame++;
      tick();
      if (isMV()) {
        // exactly one step: the accumulator holds one, and no time passes since the last frame
        this._accumulator = this._deltaTime;
        this._currentTime = this._getTimeInMsWithoutMobileSafari();
      }
      const t0 = realNow(), g0 = glTime(), r0 = ren, rg0 = rgl;
      updateMain.call(this);
      // MV renders inside updateMain (timed below as render): not part of the update
      upd += realNow() - t0 - (ren - r0);
      ugl += glTime() - g0 - (rgl - rg0);
    };
    if (isMV()) {
      const gRender = Graphics.render;
      Graphics.render = function () {
        const t0 = realNow(), g0 = glTime();
        gRender.apply(this, arguments);
        ren += realNow() - t0;
        rgl += glTime() - g0;
      };
      return;
    }
    const app = Graphics._app, render = app.render;
    app.render = function () {
      const t0 = realNow(), g0 = glTime();
      render.apply(this, arguments);
      ren += realNow() - t0;
      rgl += glTime() - g0;
    };
  };
  setTimeout(hook, 0);
})();
