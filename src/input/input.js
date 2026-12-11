// Prelude 8/11: input. Gamepads are filled in by the platform (PS4: DS4 through SDL, Phase 4);
// keyboard and mouse events come from the PC test driver through I.key / I.mouse.
(() => {
  'use strict';
  const I = globalThis.__mvmzI, G = I.G, H = I.H;

  // ---------------------------------------------------------------- gamepads (DESIGN 5.6)
  const pads = [null, null, null, null];
  class GamepadButton { constructor() { this.pressed = false; this.touched = false; this.value = 0; } }
  class Gamepad {
    constructor(index, id) {
      this.index = index; this.id = id; this.connected = true; this.mapping = 'standard';
      this.buttons = Array.from({ length: 17 }, () => new GamepadButton()); this.axes = [0, 0, 0, 0];
      this.timestamp = H.now(); this.vibrationActuator = null; this.hapticActuators = [];
    }
  }
  G.Gamepad = Gamepad; G.GamepadButton = GamepadButton;
  I.getGamepads = () => pads.slice();
  // state: {buttons: [17 values 0..1], axes: [4]} or null when unplugged
  I.setGamepad = (index, id, state) => {
    if (!state) { if (pads[index]) { const p = pads[index]; p.connected = false; pads[index] = null; I.dispatch(G, new G.GamepadEvent('gamepaddisconnected', { gamepad: p })); } return; }
    let p = pads[index];
    if (!p) { p = pads[index] = new Gamepad(index, id); I.dispatch(G, new G.GamepadEvent('gamepadconnected', { gamepad: p })); }
    for (let i = 0; i < 17; i++) { const v = state.buttons[i] || 0, b = p.buttons[i]; b.value = v; b.pressed = b.touched = v > 0.5; }
    for (let i = 0; i < 4; i++) p.axes[i] = state.axes[i] || 0;
    p.timestamp = H.now();
  };
  H.setGamepad = I.setGamepad;   // the runtime calls it with the platform's pads (runtime.c feed_pads)

  // ---------------------------------------------------------------- keyboard (PC tests)
  const KEYS = {
    8: ['Backspace', 'Backspace'], 9: ['Tab', 'Tab'], 13: ['Enter', 'Enter'], 16: ['Shift', 'ShiftLeft'], 17: ['Control', 'ControlLeft'],
    18: ['Alt', 'AltLeft'], 27: ['Escape', 'Escape'], 32: [' ', 'Space'], 33: ['PageUp', 'PageUp'], 34: ['PageDown', 'PageDown'],
    35: ['End', 'End'], 36: ['Home', 'Home'], 37: ['ArrowLeft', 'ArrowLeft'], 38: ['ArrowUp', 'ArrowUp'], 39: ['ArrowRight', 'ArrowRight'],
    40: ['ArrowDown', 'ArrowDown'], 45: ['Insert', 'Insert'], 46: ['Delete', 'Delete'], 113: ['F2', 'F2'], 114: ['F3', 'F3'],
    115: ['F4', 'F4'], 116: ['F5', 'F5'], 120: ['F9', 'F9'],
  };
  const NAMES = { enter: 13, ok: 13, escape: 27, esc: 27, cancel: 27, shift: 16, ctrl: 17, control: 17, alt: 18, space: 32, tab: 9,
    left: 37, up: 38, right: 39, down: 40, pageup: 33, pagedown: 34, backspace: 8, insert: 45, delete: 46 };
  for (const c in KEYS) NAMES[KEYS[c][0].toLowerCase()] ??= +c;   // DOM key names too: 'ArrowUp', 'F5'
  function keyInfo(k) {
    let code = typeof k === 'number' ? k : NAMES[String(k).toLowerCase()];
    if (code === undefined && String(k).length === 1) code = String(k).toUpperCase().charCodeAt(0);
    if (code === undefined) throw new Error('unknown key ' + k);
    const t = KEYS[code];
    if (t) return { keyCode: code, key: t[0], code: t[1] };
    const ch = String.fromCharCode(code);
    return { keyCode: code, key: ch.toLowerCase(), code: /[A-Z]/.test(ch) ? 'Key' + ch : /[0-9]/.test(ch) ? 'Digit' + ch : ch };
  }
  // I.key(name or keyCode, 'down' | 'up')
  I.key = (k, type) => {
    const info = keyInfo(k);
    const target = G.document.activeElement || G.document.body;
    I.dispatch(target, new G.KeyboardEvent(type === 'up' ? 'keyup' : 'keydown', Object.assign({ bubbles: true, cancelable: true, which: info.keyCode }, info)));
  };
  // I.mouse('down' | 'up' | 'move', x, y) in canvas pixels (the canvas fills the window)
  I.mouse = (type, x, y) => {
    const target = G.document.getElementsByTagName('canvas')[0] || G.document.body;
    const init = { bubbles: true, cancelable: true, clientX: x, clientY: y, pageX: x, pageY: y, layerX: x, layerY: y, button: 0, buttons: type === 'up' ? 0 : 1 };
    const t = 'mouse' + type;
    I.dispatch(target, new G.MouseEvent(t, init));
    I.dispatch(target, new G.PointerEvent('pointer' + type, init));
    if (type === 'up') I.dispatch(target, new G.MouseEvent('click', init));
  };
})();
