// Listening scenario for MV/MZ games on the PC build: drives the audio through what games do, and
// logs "CUE m:ss.s what" at each event, in WAV time, so that a listener can find it.
//   MVMZ_AUDIO_WAV=out.wav build-pc/mvmz --virtual-clock --test tests/scenarios/listen.js <game>
// Title BGM through its loop point, cursor sounds (slow, then fast and overlapping), New Game, map
// BGM, menu sounds, a battle and back (the map BGM resumes where it was), a victory ME over the
// map BGM, panned and pitched sound effects, a BGM volume change, a fade-out. A step the game does
// not allow (its own events keep the menu shut, no troop to fight) is skipped after its time limit,
// and said so.
(() => {
  const T = __mvmzTest;
  const scene = () => (window.SceneManager && SceneManager._scene ? SceneManager._scene.constructor.name : '');
  const now = () => (window.WebAudio && WebAudio._context ? WebAudio._context.currentTime : 0);
  const mmss = (t) => { t = Math.round(t * 10) / 10; return Math.floor(t / 60) + ':' + (t % 60).toFixed(1).padStart(4, '0'); };
  const cue = (what, at) => T.log('CUE ' + mmss(at === undefined ? now() : at) + '  ' + what);
  const sound = (i) => ($dataSystem && $dataSystem.sounds[i]) || null;   // 0 cursor, 1 ok, 2 cancel
  const bgm = () => AudioManager._bgmBuffer;
  const steps = [];
  // step(cond, fn, limitFrames, name): fn runs once cond holds; skipped (logged) after the limit
  const step = (cond, fn, limit, name) => steps.push({ cond, fn, limit: limit || 1800, name: name || '' });
  let i = 0, since = 0, waitUntil = 0;
  const wait = (frames) => { waitUntil = T.frame + frames; };
  const waited = () => T.frame >= waitUntil;
  const presses = (key, n, gap) => { for (let k = 0; k < n; k++) T.after(k * gap, () => T.press(key)); };

  step(() => scene() === 'Scene_Title' && SceneManager._scene._commandWindow && SceneManager._scene._commandWindow.isOpen(), () => {
    const b = bgm();
    cue('title screen: title BGM playing' + (b && b.url ? ' (' + b.url.split('/').pop() + ')' : ''));
    // stay until the BGM has wrapped at its loop point, plus 6 s (at most 4 minutes)
    let left = 30;
    if (b && b._totalTime > 0) {
      // seconds: MV converts _loopStart/_loopLength in place, MZ keeps samples and adds *Time
      const ls = b._loopStartTime !== undefined ? b._loopStartTime : b._loopStart;
      const ll = b._loopLengthTime !== undefined ? b._loopLengthTime : b._loopLength;
      const end = ll > 0 ? ls + ll : b._totalTime, pos = b.seek();
      left = Math.max(5, end - pos);
      cue('title BGM wraps here (loop ' + ls.toFixed(2) + ' s + ' + (ll || b._totalTime).toFixed(2) + ' s): listen for a click or gap', now() + left);
    }
    wait(Math.min(240, left + 6) * 60);
  }, 3600, 'title');
  step(waited, () => { cue('4 cursor moves, 1/4 s apart'); presses('ArrowDown', 4, 15); wait(80); }, 60);
  step(waited, () => { cue('8 cursor moves, fast (overlapping sounds)'); presses('ArrowUp', 8, 4); wait(60); }, 60);
  step(waited, () => {
    const w = SceneManager._scene._commandWindow, ups = Math.max(0, w.index());
    presses('ArrowUp', ups, 8);
    T.after(ups * 8 + 10, () => { cue('New Game: OK sound, title BGM fades out'); T.press('Enter'); });
  }, 60);
  step(() => scene() === 'Scene_Map' && !SceneManager.isSceneChanging(), () => { cue('map: map BGM (if the map has one)'); wait(8 * 60); }, 1800, 'map');
  step(waited, () => { cue('menu opens'); T.press('Escape'); });
  step(() => scene() === 'Scene_Menu' && SceneManager._scene._commandWindow && SceneManager._scene._commandWindow.isOpen(), () => {
    cue('menu: 6 cursor moves, then cancel back to the map'); presses('ArrowDown', 6, 10); T.after(80, () => T.press('Escape')); wait(120);
  }, 600, 'menu');
  step(() => waited() && scene() === 'Scene_Map' && !SceneManager.isSceneChanging(), () => { wait(3 * 60); }, 600, 'back to map');
  step(waited, () => {
    if (!window.$dataTroops || !$dataTroops[1] || !$dataTroops[1].members.length) { cue('no troop 1: battle skipped'); return; }
    cue('battle: battle start sound, battle BGM');
    BattleManager.setup(1, true, true);
    SceneManager.push(Scene_Battle);
    wait(10 * 60);
  }, 60);
  step(() => waited() && (scene() !== 'Scene_Battle' || BattleManager._phase !== 'init'), () => {
    if (scene() === 'Scene_Battle') {
      cue('battle aborted: back to the map, map BGM resumes where it was (not from the start)');
      // MZ processes the abort only with no command window waiting for input (an event's Abort
      // Battle runs during a turn): close them first
      const sc = SceneManager._scene;
      for (const w of [sc._partyCommandWindow, sc._actorCommandWindow]) if (w) { w.deactivate(); w.close(); }
      BattleManager.abort();
    }
  }, 1200, 'battle');
  step(() => scene() === 'Scene_Map' && !SceneManager.isSceneChanging(), () => { wait(6 * 60); }, 1800, 'map after battle');
  step(waited, () => {
    const me = $dataSystem.victoryMe;
    if (!me || !me.name) { cue('no victory ME: skipped'); wait(10); return; }
    cue('victory ME: map BGM pauses, jingle plays, then the BGM comes back');
    AudioManager.playMe(me);
    wait(12 * 60);
  }, 60);
  step(waited, () => {
    const s = sound(0);
    if (!s) return;
    cue('cursor sound: left only and higher, then right only and lower');
    AudioManager.playSe({ name: s.name, volume: 90, pitch: 150, pan: -100 });
    T.after(40, () => AudioManager.playSe({ name: s.name, volume: 90, pitch: 50, pan: 100 }));
    wait(120);
  }, 60);
  step(waited, () => { cue('BGM at half volume for 4 s'); AudioManager.bgmVolume = 50; wait(4 * 60); }, 60);
  step(waited, () => { cue('BGM back to full volume'); AudioManager.bgmVolume = 100; wait(4 * 60); }, 60);
  step(waited, () => { cue('3 s fade-out to silence'); AudioManager.fadeOutBgm(3); AudioManager.fadeOutBgs && AudioManager.fadeOutBgs(3); wait(5 * 60); }, 60);
  step(waited, () => { cue('end'); T.log('scenario done'); T.exit(0); }, 60);

  T.onFrame((f) => {
    if (i >= steps.length) return true;
    // battle messages ("... emerged!") wait for a key in plain MZ: dismiss them
    if (scene() === 'Scene_Battle' && window.$gameMessage && $gameMessage.isBusy() && f % 30 === 0) T.press('Enter');
    const s = steps[i];
    let ok = false;
    try { ok = s.cond(); } catch (_) {}
    if (ok) { try { s.fn(); } catch (e) { cue('step ' + (s.name || i) + ' failed: ' + e.message); } i++; since = f; return false; }
    // the limit runs from the end of the last wait
    if (f - Math.max(since, waitUntil) > s.limit) { cue('skipped: ' + (s.name || 'step ' + i) + ' (scene ' + scene() + ')'); i++; since = f; waitUntil = 0; }
    return false;
  });
})();
