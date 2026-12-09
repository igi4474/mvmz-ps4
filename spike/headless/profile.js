// Headless spike: instrumenting profiler (QuickJS has no sampling profiler). Loaded when
// MVMZ_PROFILE is set. At the start of a phase it wraps every method on the prototypes of the
// game's classes (Game_*, Sprite*, Window*, Scene_*, Bitmap, Tilemap, ...) and of PIXI's classes,
// plus the static functions of the managers, and records calls, inclusive and self time.
// The wrappers add overhead (a native clock read per call), so absolute numbers are inflated;
// use the split, not the sum.
(() => {
  'use strict';
  const G = globalThis, H = G.__host;
  const rec = new Map();      // label -> {n, incl, self}
  const stack = [];           // child-time accumulators
  let on = false, wrapped = 0;
  const now = H.realNow;

  function wrapFn(owner, key, label) {
    const d = Object.getOwnPropertyDescriptor(owner, key);
    if (!d || typeof d.value !== 'function' || !d.writable || d.value.__prof) return;
    const f = d.value;
    if (/^class\b/.test(Function.prototype.toString.call(f))) return;
    let r = rec.get(label);
    if (!r) { r = { n: 0, incl: 0, self: 0 }; rec.set(label, r); }
    const w = function () {
      if (!on) return f.apply(this, arguments);
      const t0 = now(); stack.push(0);
      try { return f.apply(this, arguments); }
      finally {
        const dt = now() - t0, child = stack.pop();
        r.n++; r.incl += dt; r.self += dt - child;
        if (stack.length) stack[stack.length - 1] += dt;
      }
    };
    w.__prof = true;
    Object.defineProperty(w, 'length', { value: f.length });
    if (f.prototype) w.prototype = f.prototype;   // keep old-style constructors usable
    owner[key] = w; wrapped++;
  }
  function wrapProto(name, proto) {
    if (!proto) return;
    for (const k of Object.getOwnPropertyNames(proto)) if (k !== 'constructor') wrapFn(proto, k, name + '.' + k);
  }
  const GAME = /^(Game_|Sprite|Spriteset_|Window|Scene_|Bitmap$|Tilemap$|ShaderTilemap$|WindowLayer$|Weather$|ScreenSprite$|ToneFilter$|ToneSprite$|Stage$|Point$|Rectangle$|ColorFilter$|TilingSprite$)/;
  const STATIC = /^(SceneManager|BattleManager|ImageManager|DataManager|AudioManager|SoundManager|TextManager|ColorManager|ConfigManager|StorageManager|PluginManager|EffectManager|FontManager|Graphics|Input|TouchInput|Utils|JsonEx|VisuMZ|Yanfly)$/;
  function wrapAll() {
    for (const name of Object.getOwnPropertyNames(G)) {
      let v; try { v = G[name]; } catch (_) { continue; }
      if (typeof v === 'function' && GAME.test(name)) { wrapProto(name, v.prototype); for (const k of Object.getOwnPropertyNames(v)) if (!['prototype', 'length', 'name', 'caller', 'arguments'].includes(k)) wrapFn(v, k, name + '.' + k); }
      else if (v && typeof v === 'object' && STATIC.test(name)) for (const k of Object.getOwnPropertyNames(v)) wrapFn(v, k, name + '.' + k);
      else if (typeof v === 'function' && STATIC.test(name)) for (const k of Object.getOwnPropertyNames(v)) if (!['prototype', 'length', 'name'].includes(k)) wrapFn(v, k, name + '.' + k);
    }
    if (G.PIXI) for (const name of Object.getOwnPropertyNames(PIXI)) {
      const v = PIXI[name];
      if (typeof v === 'function' && v.prototype) wrapProto('PIXI.' + name, v.prototype);
      else if (v && typeof v === 'object' && name !== 'utils') for (const k of Object.getOwnPropertyNames(v)) {
        const c = v[k]; if (typeof c === 'function' && c.prototype && /^[A-Z]/.test(k)) wrapProto('PIXI.' + name + '.' + k, c.prototype);
      }
    }
    H.log('profile: wrapped ' + wrapped + ' functions');
  }
  let frames = 0;
  G.__profile = {
    start() { if (!wrapped) wrapAll(); for (const r of rec.values()) { r.n = 0; r.incl = 0; r.self = 0; } frames = 0; on = true; },
    frame() { if (on) frames++; },
    stop(phase) {
      if (!on) return; on = false;
      const rows = [...rec.entries()].filter(([, r]) => r.n);
      const f = Math.max(1, frames);
      const fmt = ([k, r]) => `  ${(r.self / f).toFixed(3).padStart(7)} ms self ${(r.incl / f).toFixed(3).padStart(7)} ms incl ${(r.n / f).toFixed(1).padStart(8)} calls  ${k}`;
      H.log(`PROFILE ${phase} (${f} frames, per frame) top self time:\n` + rows.sort((a, b) => b[1].self - a[1].self).slice(0, 35).map(fmt).join('\n'));
      H.log(`PROFILE ${phase} top inclusive time:\n` + rows.sort((a, b) => b[1].incl - a[1].incl).slice(0, 25).map(fmt).join('\n'));
    },
  };
})();
