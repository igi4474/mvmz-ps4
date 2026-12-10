// Prelude 1/11: shared internals, timers, events, error reporting.
// The prelude files share one hidden object, __mvmzI; boot.js removes the globals at the end.
// Native functions come from __mvmz (src/js/runtime.c, loop.c, text.c, image.c, nwjs/fs.c).
(() => {
  'use strict';
  const G = globalThis;
  const H = G.__mvmz;
  const I = { H, G };
  Object.defineProperty(G, '__mvmzI', { value: I, configurable: true });

  I.log = (s) => H.log(String(s));
  // messages logged once per key (unsupported APIs reached by a game)
  const once = new Set();
  I.logOnce = (key, s) => { if (!once.has(key)) { once.add(key); H.log(s || key); } };

  // ---------------------------------------------------------------- timers
  const wrapTimer = (fn, args) => (args.length ? () => fn.apply(G, args) : () => fn.call(G));
  const toFn = (fn) => {
    if (typeof fn === 'function') return fn;
    // a string is evaluated like a browser does (rare: old plugins)
    const src = String(fn);
    return () => (0, eval)(src);
  };
  G.setTimeout = function setTimeout(fn, delay, ...args) { return H.setTimer(wrapTimer(toFn(fn), args), +delay || 0, false); };
  G.setInterval = function setInterval(fn, delay, ...args) { return H.setTimer(wrapTimer(toFn(fn), args), +delay || 0, true); };
  G.clearTimeout = function clearTimeout(id) { if (id) H.clearTimer(+id); };
  G.clearInterval = function clearInterval(id) { if (id) H.clearTimer(+id); };
  G.setImmediate = function setImmediate(fn, ...args) { return H.setTimer(wrapTimer(fn, args), 0, false); };
  G.clearImmediate = G.clearTimeout;
  G.queueMicrotask = function queueMicrotask(fn) { Promise.resolve().then(fn); };
  G.requestAnimationFrame = function requestAnimationFrame(fn) { return H.requestFrame(fn); };
  G.cancelAnimationFrame = function cancelAnimationFrame(id) { H.cancelFrame(+id); };
  G.webkitRequestAnimationFrame = G.requestAnimationFrame;
  I.queueTask = (fn) => H.queueTask(fn);

  G.performance = {
    now: H.now,
    timeOrigin: Date.now() - H.now(),
    mark() {}, measure() {}, clearMarks() {}, clearMeasures() {},
    getEntries: () => [], getEntriesByName: () => [], getEntriesByType: () => [],
    get memory() { const m = H.memoryUsage(); return { usedJSHeapSize: m.heapUsed, totalJSHeapSize: m.heapTotal, jsHeapSizeLimit: 2147483648 }; },
  };

  // ---------------------------------------------------------------- events
  class Event {
    constructor(type, init) {
      if (arguments.length < 1) throw new TypeError("Failed to construct 'Event': 1 argument required");
      this.type = String(type);
      this.bubbles = !!(init && init.bubbles);
      this.cancelable = !!(init && init.cancelable);
      this.target = null; this.currentTarget = null; this.srcElement = null;
      this.defaultPrevented = false; this.eventPhase = 0; this.isTrusted = false;
      this.timeStamp = H.now();
      this._stop = false; this._stopNow = false;
    }
    preventDefault() { if (this.cancelable) this.defaultPrevented = true; }
    get returnValue() { return !this.defaultPrevented; }
    set returnValue(v) { if (!v) this.preventDefault(); }
    stopPropagation() { this._stop = true; }
    stopImmediatePropagation() { this._stop = true; this._stopNow = true; }
    composedPath() { return this.target ? [this.target] : []; }
  }
  Event.NONE = 0; Event.CAPTURING_PHASE = 1; Event.AT_TARGET = 2; Event.BUBBLING_PHASE = 3;
  G.Event = Event;
  const withInit = (Base, keys) => class extends Base {
    constructor(type, init) { super(type, init); for (const k in keys) this[k] = init && init[k] !== undefined ? init[k] : keys[k]; }
  };
  const mods = { ctrlKey: false, shiftKey: false, altKey: false, metaKey: false };
  G.CustomEvent = withInit(Event, { detail: null });
  G.UIEvent = withInit(Event, { view: null, detail: 0 });
  G.KeyboardEvent = withInit(G.UIEvent, Object.assign({ key: '', code: '', keyCode: 0, which: 0, charCode: 0, location: 0, repeat: false }, mods));
  G.MouseEvent = withInit(G.UIEvent, Object.assign({ button: 0, buttons: 0, clientX: 0, clientY: 0, pageX: 0, pageY: 0, screenX: 0, screenY: 0, layerX: 0, layerY: 0, movementX: 0, movementY: 0, relatedTarget: null }, mods));
  G.PointerEvent = withInit(G.MouseEvent, { pointerId: 1, pointerType: 'mouse', isPrimary: true, width: 1, height: 1, pressure: 0 });
  G.WheelEvent = withInit(G.MouseEvent, { deltaX: 0, deltaY: 0, deltaZ: 0, deltaMode: 0 });
  G.TouchEvent = withInit(G.UIEvent, Object.assign({ touches: [], targetTouches: [], changedTouches: [] }, mods));
  G.FocusEvent = withInit(G.UIEvent, { relatedTarget: null });
  G.ErrorEvent = withInit(Event, { message: '', filename: '', lineno: 0, colno: 0, error: null });
  G.ProgressEvent = withInit(Event, { lengthComputable: false, loaded: 0, total: 0 });
  G.PromiseRejectionEvent = withInit(Event, { promise: null, reason: undefined });
  G.GamepadEvent = withInit(Event, { gamepad: null });

  const LISTENERS = Symbol('listeners');
  class EventTarget {
    addEventListener(type, fn, opts) {
      if (!fn) return;
      const capture = typeof opts === 'boolean' ? opts : !!(opts && opts.capture);
      const L = this[LISTENERS] || (Object.defineProperty(this, LISTENERS, { value: Object.create(null) }), this[LISTENERS]);
      const list = L[type] || (L[type] = []);
      if (list.some((l) => l.fn === fn && l.capture === capture)) return;
      list.push({ fn, capture, once: !!(opts && typeof opts === 'object' && opts.once) });
    }
    removeEventListener(type, fn, opts) {
      const capture = typeof opts === 'boolean' ? opts : !!(opts && opts.capture);
      const list = this[LISTENERS] && this[LISTENERS][type];
      if (!list) return;
      const i = list.findIndex((l) => l.fn === fn && l.capture === capture);
      if (i >= 0) { list[i].removed = true; list.splice(i, 1); }
    }
    dispatchEvent(ev) { dispatch(this, ev); return !ev.defaultPrevented; }
  }
  G.EventTarget = EventTarget;
  I.LISTENERS = LISTENERS;

  function invoke(target, ev, phaseCapture) {
    const list = target[LISTENERS] && target[LISTENERS][ev.type];
    if (!list) return;
    for (const l of list.slice()) {
      if (l.removed || l.capture !== phaseCapture && ev.eventPhase !== 2) continue;
      if (l.once) target.removeEventListener(ev.type, l.fn, l.capture);
      try {
        if (typeof l.fn === 'function') l.fn.call(target, ev); else if (l.fn && typeof l.fn.handleEvent === 'function') l.fn.handleEvent(ev);
      } catch (e) { reportError(e); }
      if (ev._stopNow) return;
    }
  }
  function invokeHandler(target, ev) {
    const h = target['on' + ev.type];
    if (typeof h !== 'function') return;
    try {
      const r = h.call(target, ev);
      if (r === false && ev.type !== 'error') ev.preventDefault();
    } catch (e) { reportError(e); }
  }
  // Capture from the window down, target, then bubble up (only when ev.bubbles).
  function dispatch(target, ev) {
    if (!(ev instanceof Event)) { const e = new Event(ev.type); Object.assign(e, ev); ev = e; }
    ev.target = ev.srcElement = target;
    const path = [];
    for (let n = target.parentNode; n; n = n.parentNode) path.push(n);
    if (path.length && path[path.length - 1] === G.document) path.push(G);
    ev._stop = ev._stopNow = false;
    ev.eventPhase = 1;
    for (let i = path.length - 1; i >= 0 && !ev._stop; i--) { ev.currentTarget = path[i]; invoke(path[i], ev, true); }
    if (!ev._stop) {
      ev.eventPhase = 2; ev.currentTarget = target;
      invoke(target, ev, true);
      if (!ev._stopNow) invokeHandler(target, ev);
    }
    if (ev.bubbles) {
      ev.eventPhase = 3;
      for (let i = 0; i < path.length && !ev._stop; i++) { ev.currentTarget = path[i]; invoke(path[i], ev, false); if (!ev._stopNow) invokeHandler(path[i], ev); }
    }
    ev.eventPhase = 0; ev.currentTarget = null;
    return !ev.defaultPrevented;
  }
  I.dispatch = dispatch;
  I.fire = (target, type, init) => dispatch(target, Object.assign(new Event(type), init || {}));

  // window = the global object, with EventTarget's methods
  for (const k of ['addEventListener', 'removeEventListener', 'dispatchEvent']) {
    Object.defineProperty(G, k, { value: EventTarget.prototype[k], writable: true, configurable: true });
  }

  // ---------------------------------------------------------------- console
  // Chrome-style formatting (%s %d %i %f %o %O %c; %c styles are dropped) and readable objects,
  // printed on one log line per call.
  const show = (v, depth) => {
    if (typeof v === 'string') return depth ? JSON.stringify(v) : v;
    if (typeof v === 'function') return 'ƒ ' + (v.name || 'anonymous') + '()';
    if (typeof v === 'symbol' || typeof v === 'bigint') return String(v);
    if (v === null || typeof v !== 'object') return String(v);
    if (v instanceof Error) return v.stack && String(v.stack).indexOf(String(v.message)) >= 0 ? String(v.stack) : v.name + ': ' + v.message + (v.stack ? '\n' + v.stack : '');
    if (depth > 1) return Array.isArray(v) ? '[…]' : '{…}';
    try {
      if (Array.isArray(v)) return '[' + v.slice(0, 20).map((x) => show(x, depth + 1)).join(', ') + (v.length > 20 ? ', …' : '') + ']';
      if (ArrayBuffer.isView(v)) return v.constructor.name + '(' + v.length + ')';
      const name = v.constructor && v.constructor !== Object ? v.constructor.name + ' ' : '';
      const keys = Object.keys(v);
      return name + '{' + keys.slice(0, 12).map((k) => k + ': ' + show(v[k], depth + 1)).join(', ') + (keys.length > 12 ? ', …' : '') + '}';
    } catch (_) { return String(v); }
  };
  const format = (args) => {
    let i = 0, head = '';
    if (typeof args[0] === 'string' && args[0].indexOf('%') >= 0) {
      i = 1;
      head = args[0].replace(/%[sdifoOc%]/g, (m) => {
        if (m === '%%') return '%';
        if (i >= args.length) return m;
        const v = args[i++];
        if (m === '%c') return '';
        if (m === '%d' || m === '%i') return String(parseInt(v, 10));
        if (m === '%f') return String(parseFloat(v));
        if (m === '%s') return typeof v === 'string' ? v : show(v, 1);
        return show(v, 1);
      });
    }
    const rest = args.slice(i).map((v) => show(v, 0));
    return (i ? [head.trim(), ...rest] : rest).join(' ');
  };
  const C = G.console, nativeLog = C.log, nativeWarn = C.warn, nativeError = C.error;
  const counts = new Map(), timers = new Map();
  Object.assign(C, {
    log: (...a) => nativeLog(format(a)), info: (...a) => nativeLog(format(a)), debug: (...a) => nativeLog(format(a)),
    warn: (...a) => nativeWarn(format(a)), error: (...a) => nativeError(format(a)),
    trace: (...a) => nativeLog(format(a) + '\n' + new Error().stack.split('\n').slice(1).join('\n')),
    assert: (c, ...a) => { if (!c) nativeError('Assertion failed' + (a.length ? ': ' + format(a) : '')); },
    dir: (v) => nativeLog(show(v, 0)), dirxml: (v) => nativeLog(show(v, 0)), table: (v) => nativeLog(show(v, 0)),
    group: (...a) => { if (a.length) nativeLog(format(a)); }, groupCollapsed: (...a) => { if (a.length) nativeLog(format(a)); }, groupEnd() {},
    count: (l = 'default') => { const n = (counts.get(l) || 0) + 1; counts.set(l, n); nativeLog(l + ': ' + n); },
    countReset: (l = 'default') => counts.delete(l),
    time: (l = 'default') => timers.set(l, H.now()),
    timeLog: (l = 'default', ...a) => nativeLog(l + ': ' + (H.now() - (timers.get(l) || H.now())).toFixed(3) + ' ms' + (a.length ? ' ' + format(a) : '')),
    timeEnd: (l = 'default') => { nativeLog(l + ': ' + (H.now() - (timers.get(l) || H.now())).toFixed(3) + ' ms'); timers.delete(l); },
    clear() {}, profile() {}, profileEnd() {}, timeStamp() {},
  });

  // ---------------------------------------------------------------- errors
  // Uncaught exceptions (from tasks, timers, frames, scripts): window 'error' event as in Chrome,
  // then the log (with the stack, which Chrome's console shows too).
  function reportError(e) {
    const msg = e && e.message !== undefined ? String(e.message) : String(e);
    const stack = e && e.stack ? String(e.stack) : '';
    let handled = false;
    try {
      const ev = new G.ErrorEvent('error', { cancelable: true, message: 'Uncaught ' + (e && e.name ? e.name + ': ' : '') + msg, error: e });
      const h = G.onerror;
      if (typeof h === 'function') {
        try { if (h.call(G, ev.message, ev.filename, 0, 0, e) === true) handled = true; } catch (e2) { H.log('[error in onerror] ' + e2); }
      }
      invoke(G, Object.assign(ev, { target: G, currentTarget: G, eventPhase: 2 }), false);
      if (ev.defaultPrevented) handled = true;
    } catch (_) {}
    H.log('[uncaught] ' + (stack && stack.indexOf(msg) >= 0 ? stack : msg + (stack ? '\n' + stack : '')) + (handled ? ' (handled by the game)' : ''));
  }
  I.reportError = reportError;
  G.reportError = reportError;
  H.setErrorHandler(reportError);
})();
