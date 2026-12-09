// In-page helpers for the driver: a fake "standard" gamepad (headless Chromium has none) whose
// property reads are recorded like a real Gamepad, and a quiet game-state query.
(() => {
  'use strict';
  const G = globalThis, T = G.__trace;
  if (!T || G.__bot) return;
  const R = Reflect;
  // WSL2 steps its wall clock backwards (measured: up to ~7 s, several times a minute). MV 1.6's
  // Graphics.render computes a frame-skip count from Date.now() deltas; a negative delta makes it
  // negative forever and the game never draws again. Real PCs rarely do this, so the harness pins
  // Date.now to the monotonic clock (the PS4 runtime must do the same).
  {
    const pn = performance.now.bind(performance), t0 = performance.timeOrigin;
    const now = function now() { return Math.floor(t0 + pn()); };
    Object.defineProperty(Date, 'now', { value: now, writable: true, configurable: true });
  }
  const pad = { on: false, buttons: new Array(17).fill(0), axes: [0, 0, 0, 0], ts: 0 };
  const btn = (i) => new Proxy({}, {
    get(_, k) {
      if (typeof k !== 'string') return undefined;
      T.rec('GamepadButton.' + k + ' [get]');
      const v = pad.buttons[i];
      if (k === 'pressed' || k === 'touched') return !!v;
      if (k === 'value') return v ? 1 : 0;
      T.rec('missing ' + k, () => 'GamepadButton');
      return undefined;
    },
  });
  const buttons = Array.from({ length: 17 }, (_, i) => btn(i));
  const gp = new Proxy({}, {
    get(_, k) {
      if (typeof k !== 'string') return undefined;
      T.rec('Gamepad.' + k + ' [get]');
      switch (k) {
        case 'id': return 'Wireless Controller (STANDARD GAMEPAD Vendor: 054c Product: 09cc)';
        case 'index': return 0;
        case 'connected': return true;
        case 'mapping': return 'standard';
        case 'timestamp': return pad.ts;
        case 'buttons': return buttons;
        case 'axes': return pad.axes.slice();
        case 'vibrationActuator': return { playEffect: () => { T.rec('GamepadHapticActuator.playEffect'); return Promise.resolve('complete'); }, reset: () => Promise.resolve('complete') };
        case 'hapticActuators': return [];
      }
      T.rec('missing ' + k, () => 'Gamepad');
      return undefined;
    },
  });
  const inner = Navigator.prototype.getGamepads; // already recorded by the tracer wrapper
  Navigator.prototype.getGamepads = function () {
    const r = R.apply(inner, this, []);
    return pad.on ? [gp, null, null, null] : r;
  };
  const sceneName = () => { try { return SceneManager._scene ? SceneManager._scene.constructor.name : null; } catch (_) { return null; } };
  Object.defineProperty(G, '__bot', {
    enumerable: false, configurable: false,
    value: Object.freeze({
      setPad(on) {
        pad.on = !!on; pad.ts = T.quiet(() => performance.now());
        const ev = new Event(on ? 'gamepadconnected' : 'gamepaddisconnected');
        Object.defineProperty(ev, 'gamepad', { value: gp });
        G.dispatchEvent(ev);
      },
      button(i, down) { pad.buttons[i] = down ? 1 : 0; pad.ts = T.quiet(() => performance.now()); },
      axis(i, v) { pad.axes[i] = v; pad.ts = T.quiet(() => performance.now()); },
      state() {
        return T.quiet(() => {
          const s = { scene: sceneName() };
          try { s.engine = typeof Utils !== 'undefined' ? Utils.RPGMAKER_NAME + ' ' + Utils.RPGMAKER_VERSION : null; } catch (_) {}
          try { s.mapId = typeof $gameMap !== 'undefined' && $gameMap ? $gameMap.mapId() : null; } catch (_) {}
          try { s.msg = typeof $gameMessage !== 'undefined' && $gameMessage ? $gameMessage.isBusy() : null; } catch (_) {}
          try { s.pixi = typeof PIXI !== 'undefined' ? PIXI.VERSION : null; } catch (_) {}
          try {
            const r = Graphics._renderer || (Graphics._app && Graphics._app.renderer);
            s.gfx = { type: r ? r.type : null, lost: r && r.gl ? r.gl.isContextLost() : null, skip: Graphics._skipCount, frames: Graphics.frameCount };
          } catch (_) {}
          try { const ep = document.getElementById('ErrorPrinter'); if (ep && ep.textContent.trim()) s.halted = ep.textContent.trim().slice(0, 200); } catch (_) {}
          return s;
        });
      },
    }),
  });
})();
