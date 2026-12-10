// Helpers for the API tests (tests/api/*.js), loaded first: mvmz --test lib.js --test x.js fixture
// Each test file calls test(name, fn); fn may return a promise. done() after the last one
// prints "RESULT: all N passed" or the failures, and exits (0 / 1).
(() => {
  const T = __mvmzTest;
  const tests = [];
  let failures = 0, passed = 0;
  const show = (v) => { try { return typeof v === 'string' ? JSON.stringify(v) : JSON.stringify(v) ?? String(v); } catch (_) { return String(v); } };
  globalThis.eq = (got, want, what) => {
    if (show(got) !== show(want)) throw new Error((what ? what + ': ' : '') + 'got ' + show(got) + ', want ' + show(want));
  };
  globalThis.ok = (v, what) => { if (!v) throw new Error((what || 'condition') + ' is false'); };
  globalThis.throws = (fn, check, what) => {
    let e = null;
    try { fn(); } catch (x) { e = x; }
    if (!e) throw new Error((what || 'call') + ' did not throw');
    if (check) check(e);
  };
  globalThis.test = (name, fn) => tests.push([name, fn]);
  // frames(n): a promise resolved n frames later
  globalThis.frames = (n) => new Promise((res) => T.after(n, res));
  globalThis.done = async () => {
    for (const [name, fn] of tests) {
      try {
        await Promise.race([fn(), new Promise((_, rej) => T.after(600, () => rej(new Error('timed out'))))]);
        passed++;
      } catch (e) {
        failures++;
        T.log('FAIL ' + name + ': ' + (e && e.message) + (e && e.stack ? '\n' + e.stack : ''));
      }
    }
    T.log(failures ? 'RESULT: ' + failures + ' failed, ' + passed + ' passed' : 'RESULT: all ' + passed + ' passed');
    T.exit(failures ? 1 : 0);
  };
  // run after the page has loaded (window 'load')
  globalThis.runAfterLoad = () => window.addEventListener('load', () => setTimeout(done, 0));
})();
