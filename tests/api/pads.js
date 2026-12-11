// Gamepads fed by the platform (runtime.c feed_pads), here the PC test pad (MVMZ_TEST_PADS=1, see
// src/platform/pc/main.c): button 0 held 30 frames in every 60, left stick (0.5, -0.25).
let connected = null;   // listening from before the first frame, when the pad appears
window.addEventListener('gamepadconnected', (e) => { connected = e.gamepad; });
test('platform pads reach navigator.getGamepads', async () => {
  await frames(3);
  const p = navigator.getGamepads()[0];
  ok(p && p.connected, 'pad 0 connected');
  ok(connected === p, 'gamepadconnected fired with it');
  eq([p.id, p.mapping, p.buttons.length, p.axes.length], ['mvmz test pad', 'standard', 17, 4]);
  eq([p.axes[0], p.axes[1]], [0.5, -0.25]);
  eq(navigator.getGamepads()[1], null, 'pad 1 unplugged');
  const seen = new Set();
  for (let i = 0; i < 70; i++) { seen.add(navigator.getGamepads()[0].buttons[0].pressed); await frames(1); }
  eq([...seen].sort(), [false, true], 'button 0 goes down and up');
});
runAfterLoad();
