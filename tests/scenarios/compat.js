// Compatibility scenario (MV and MZ, any engine): start, New Game, map (walk), menu (items), save,
// battle, audio, back to the title, Continue -> load the save, map again. Each step logs one line
//   COMPAT <step> <json>
// with what it saw; the same game on two engines must give the same lines (Math.random is seeded,
// the clock is virtual). Ends with "COMPAT done" and exit 0, or "COMPAT stuck" and exit 3.
//   PC:  build-pc/mvmz --virtual-clock --test tests/scenarios/compat.js <game>
//   PS4: launch.txt "test /data/mvmz-ps4/compat.js" and "virtual-clock"
// The save goes to the highest empty slot and is removed at the end, with its global-info entry:
// the player's own saves are not touched, except MZ's autosave (slot 0), which the New Game rewrites.
(() => {
  const T = __mvmzTest;
  let MZ = false;   // known once the game's scripts have run (this script runs before them)
  let seed = 1;   // mulberry32, as tools/bench/mz-bench.js
  Math.random = () => {
    seed = (seed + 0x6d2b79f5) | 0;
    let t = seed;
    t = Math.imul(t ^ (t >>> 15), t | 1);
    t ^= t + Math.imul(t ^ (t >>> 7), t | 61);
    return ((t ^ (t >>> 14)) >>> 0) / 4294967296;
  };
  const scene = () => (window.SceneManager && SceneManager._scene ? SceneManager._scene.constructor.name : '');
  const ready = () => !SceneManager.isSceneChanging() && !!SceneManager._scene &&
    (MZ ? SceneManager._scene.isStarted() : SceneManager._sceneStarted);
  const out = (step, o) => console.log('COMPAT ' + step + ' ' + JSON.stringify(o));
  const where = () => ({ map: $gameMap.mapId(), x: $gamePlayer.x, y: $gamePlayer.y, dir: $gamePlayer.direction() });
  const party = () => $gameParty.members().map((a) => [a.actorId(), a.level, a.hp, a.mp]);
  const exists = (id) => (MZ ? DataManager.savefileExists(id) : StorageManager.exists(id));
  let slot = 0, saved = null, t0 = 0;
  const steps = [];
  const step = (name, cond, fn, limit) => steps.push({ name, cond, fn, limit: limit || 1800 });
  let waitUntil = 0;
  const wait = (n) => { waitUntil = T.frame + n; };
  const waited = () => T.frame >= waitUntil;
  // a command window's handler by symbol (plugins reorder or add commands; the symbols stay)
  const command = (w, symbol) => {
    const i = w.findSymbol(symbol);
    if (i < 0) return false;
    w.select(i);
    w.callOkHandler();
    return true;
  };

  step('title', () => scene() === 'Scene_Title' && SceneManager._scene._commandWindow && SceneManager._scene._commandWindow.isOpen(),
    () => {
      MZ = Utils.RPGMAKER_NAME === 'MZ';
      for (let id = DataManager.maxSavefiles(); id >= 1 && !slot; id--) if (!exists(id)) slot = id;
      out('title', { frame: T.frame > 0, mz: MZ, commands: SceneManager._scene._commandWindow._list.map((c) => c.symbol), slot });
      T.shot('title');
      wait(10);
    });
  step('new game', waited, () => { t0 = T.frame; command(SceneManager._scene._commandWindow, 'newGame'); });
  step('map', () => scene() === 'Scene_Map' && ready(), () => { out('map', where()); wait(30); });
  // walk: right 24 frames, down 24, left 24, up 24 (blocked steps are fine: the result must match)
  step('walk', waited, () => {
    ['ArrowRight', 'ArrowDown', 'ArrowLeft', 'ArrowUp'].forEach((k, i) => {
      T.after(i * 30 + 1, () => T.key(k, 'down'));
      T.after(i * 30 + 25, () => T.key(k, 'up'));
    });
    wait(150);
  });
  step('walked', () => waited() && !$gamePlayer.isMoving() && !$gameMessage.isBusy(), () => {
    out('walked', where());
    T.shot('map');
    SceneManager.push(Scene_Menu);
  }, 3000);
  step('menu', () => scene() === 'Scene_Menu' && ready(), () => {
    out('menu', { commands: SceneManager._scene._commandWindow._list.map((c) => c.symbol), gold: $gameParty.gold(), party: party() });
    T.shot('menu');
    wait(20);
  });
  step('items', waited, () => { command(SceneManager._scene._commandWindow, 'item'); });
  step('item list', () => scene() === 'Scene_Item' && ready(), () => {
    out('items', { items: $gameParty.allItems().map((it) => it.id + ':' + $gameParty.numItems(it)) });
    T.shot('items');
    wait(20);
  });
  step('back to map', waited, () => SceneManager.goto(Scene_Map));
  step('save screen', () => scene() === 'Scene_Map' && ready(), () => SceneManager.push(Scene_Save));
  step('save', () => scene() === 'Scene_Save' && ready(), () => {
    T.shot('save-screen');
    saved = where();
    $gameSystem.onBeforeSave();
    if (MZ) {
      $gameSystem.setSavefileId(slot);
      DataManager.saveGame(slot).then(() => { saved.ok = true; }, (e) => { saved.ok = false; saved.error = String(e); });
    } else {
      saved.ok = DataManager.saveGame(slot);
    }
    wait(30);
  });
  step('saved', () => waited() && saved.ok !== undefined, () => {
    out('saved', { slot, ok: saved.ok, error: saved.error, exists: exists(slot) });
    SceneManager.goto(Scene_Map);
  });
  // battle: troop 1, else the first with members; OK every 10 frames; 600 frames, then aborted
  let battle = null;
  step('battle', () => scene() === 'Scene_Map' && ready(), () => {
    const ok = (i) => $dataTroops[i] && $dataTroops[i].members.some((m) => $dataEnemies[m.enemyId]);
    let troop = ok(1) ? 1 : $dataTroops.findIndex((t, i) => i > 0 && ok(i));
    if (troop < 1) { out('battle', { skipped: 'no troop with members' }); battle = { skipped: true }; return; }
    BattleManager.setup(troop, true, false);
    SceneManager.push(Scene_Battle);
    battle = { troop, start: T.frame };
  });
  step('in battle', () => battle.skipped || (scene() === 'Scene_Battle' && ready()), () => {
    if (battle.skipped) return;
    for (const b of $gameTroop.members().concat($gameParty.members())) {   // nobody falls (as mz-bench)
      b.addParam(0, 900000);
      b.setHp(b.mhp);
    }
    for (let k = 1; k <= 60; k++) T.after(k * 10, () => T.press('Enter', 3));
    wait(605);
  });
  step('battle result', () => battle.skipped || waited(), () => {
    if (battle.skipped) return;
    out('battle', { troop: battle.troop, turn: $gameTroop.turnCount(), phase: BattleManager._phase,
      enemies: $gameTroop.members().map((e) => e.hp), party: party() });
    T.shot('battle');
    BattleManager.abort();
  });
  step('after battle', () => scene() === 'Scene_Map' && ready(), () => {
    // audio: what the mixer has played so far, then a sound effect
    const se = $dataSystem.sounds && $dataSystem.sounds.find((s) => s && s.name);
    if (se) AudioManager.playSe(se);
    const a = T.audioStats();
    out('audio', { bgm: !!(AudioManager._currentBgm && AudioManager._currentBgm.name), se: se ? se.name : null,
      buffers: a.buffers > 0, frames: a.frames > 0 });
    wait(30);
  });
  step('to title', waited, () => SceneManager.goto(Scene_Title));
  step('continue', () => scene() === 'Scene_Title' && SceneManager._scene._commandWindow && SceneManager._scene._commandWindow.isOpen(),
    () => { wait(10); });
  // a title menu without Continue (plugins can drop it): the load screen directly
  step('load screen', waited, () => { if (!command(SceneManager._scene._commandWindow, 'continue')) SceneManager.push(Scene_Load); });
  step('load', () => scene() === 'Scene_Load' && ready(), () => {
    const sc = SceneManager._scene, w = sc._listWindow;
    if (MZ) w.selectSavefile(slot);
    else {
      // the row whose file is the slot, as the scene numbers them: save plugins put autosaves (or
      // other rows) first, so row slot - 1 is not always file slot (mv-coffin: one autosave row)
      let row = -1;
      for (let i = 0; i < w.maxItems() && row < 0; i++) { w.select(i); if (sc.savefileId() === slot) row = i; }
      w.select(row >= 0 ? row : slot - 1);
      out('load row', { row, file: sc.savefileId() });
    }
    T.shot('load-screen');
    wait(10);
  });
  step('load ok', waited, () => SceneManager._scene.onSavefileOk());
  // save plugins (YEP_SaveCore) open a Load / Delete menu, then maybe a confirmation (which loads
  // after a timer): both answered once, then left alone (another press would hold the scene open)
  let confirmed = false;
  const loadMenus = () => {
    const sc = SceneManager._scene;
    if (confirmed || scene() !== 'Scene_Load' || T.frame % 10) return;
    if (sc._confirmWindow && sc._confirmWindow.active) { command(sc._confirmWindow, 'confirm'); confirmed = true; }
    else if (sc._actionWindow && sc._actionWindow.active) command(sc._actionWindow, 'load');
  };
  step('loaded', () => { loadMenus(); return scene() === 'Scene_Map' && ready(); }, () => {
    const now = where();
    out('loaded', { ...now, same: now.map === saved.map && now.x === saved.x && now.y === saved.y, party: party() });
    T.shot('loaded');
    wait(30);
  });
  step('cleanup', waited, () => {
    // remove the test save and its global-info entry
    if (MZ) {
      StorageManager.remove(DataManager.makeSavename(slot));
      DataManager._globalInfo[slot] = null;
      DataManager.saveGlobalInfo();
    } else {
      StorageManager.remove(slot);
      const info = DataManager.loadGlobalInfo();
      info[slot] = null;
      DataManager.saveGlobalInfo(info);
    }
    wait(30);
  });
  step('done', waited, () => {
    out('done', { removed: !exists(slot) });
    T.exit(0);
  });

  let i = 0, since = 0, lastScene = '', stuckAt = 0;
  T.onFrame((f) => {
    if (scene() !== lastScene) { lastScene = scene(); T.log('scene ' + lastScene + ' at frame ' + f + ' (step ' + (steps[i] ? steps[i].name : 'end') + ')'); }
    if (window.DataManager && !DataManager.__compatHooked && DataManager.loadGame) {
      DataManager.__compatHooked = true;
      const load = DataManager.loadGame;
      DataManager.loadGame = function (id) {
        let r;
        try { r = load.apply(this, arguments); } catch (e) { T.log('loadGame(' + id + ') threw ' + (e && e.stack || e)); throw e; }
        if (r && typeof r.then === 'function') r.then((v) => T.log('loadGame(' + id + ') -> ' + v), (e) => T.log('loadGame(' + id + ') rejected ' + e));
        else T.log('loadGame(' + id + ') -> ' + r);
        return r;
      };
    }
    if (stuckAt) { if (f >= stuckAt) { T.exit(3); return true; } return false; }   // the stuck shot is written first
    if (i >= steps.length) return true;
    // messages on the map (opening cutscenes, events walked into): answered with OK
    if (f % 15 === 0 && scene() === 'Scene_Map' && window.$gameMessage && $gameMessage.isBusy()) T.press('Enter', 3);
    const s = steps[i];
    let ok = false;
    try { ok = s.cond(); } catch (e) { ok = false; }
    if (ok) {
      try { s.fn(); } catch (e) { out('error', { step: s.name, error: String(e && e.stack || e) }); }
      i++; since = f; return false;
    }
    if (f - since > s.limit) {
      const sc = SceneManager._scene || {};
      const win = (w) => w && { active: w.active, open: w.isOpen(), index: w.index(), symbols: w._list && w._list.map((c) => c.symbol) };
      out('stuck', { step: s.name, scene: scene(), message: !!(window.$gameMessage && $gameMessage.isBusy()),
        windows: { list: win(sc._listWindow), action: win(sc._actionWindow), confirm: win(sc._confirmWindow) } });
      T.shot('stuck');
      stuckAt = f + 3;
      return false;
    }
    return false;
  });
})();
