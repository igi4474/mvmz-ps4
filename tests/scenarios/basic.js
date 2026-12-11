// Scenario for MV/MZ games on the PC build (not a ctest: games are not in the repo):
//   build-pc/mvmz --virtual-clock --shots DIR --test tests/scenarios/basic.js <game>
// Title -> New Game -> map -> menu, with a screenshot at each step (title, map, menu, menu-item).
(() => {
  const T = __mvmzTest;
  const scene = () => (window.SceneManager && SceneManager._scene ? SceneManager._scene.constructor.name : '');
  const steps = [];
  const step = (cond, fn, limit) => steps.push({ cond, fn, limit: limit || 1800 });
  let i = 0, since = 0, waitUntil = 0;
  step(() => scene() === 'Scene_Title' && SceneManager._scene._commandWindow && SceneManager._scene._commandWindow.isOpen(),
    () => { T.shot('title'); waitUntil = T.frame + 2; });
  // with saves, Continue is preselected: move to New Game (the first command) first
  step(() => T.frame >= waitUntil, () => {
    const w = SceneManager._scene._commandWindow;
    const ups = Math.max(0, w.index());
    for (let k = 0; k < ups; k++) T.after(k * 8, () => T.press('ArrowUp'));
    T.after(ups * 8 + 4, () => T.press('Enter'));
  });
  step(() => scene() === 'Scene_Map' && !SceneManager.isSceneChanging(), () => { waitUntil = T.frame + 90; });
  step(() => T.frame >= waitUntil, () => { T.shot('map'); T.press('Escape'); });
  step(() => scene() === 'Scene_Menu' && SceneManager._scene._commandWindow && SceneManager._scene._commandWindow.isOpen(),
    () => { waitUntil = T.frame + 20; });
  step(() => T.frame >= waitUntil, () => { T.shot('menu'); T.press('Enter'); });
  step(() => scene() === 'Scene_Item', () => { waitUntil = T.frame + 40; });
  step(() => T.frame >= waitUntil, () => { T.shot('menu-item'); waitUntil = T.frame + 2; });
  step(() => T.frame >= waitUntil, () => { T.log('scenario done'); T.exit(0); });
  T.onFrame((f) => {
    if (i >= steps.length) return true;
    const s = steps[i];
    if (s.cond()) { s.fn(); i++; since = f; return false; }
    if (f - since > s.limit) { T.log('scenario stuck at step ' + i + ' (scene ' + scene() + ')'); T.shot('stuck'); T.exit(3); return true; }
    return false;
  });
})();
