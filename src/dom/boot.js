// Prelude 11/11: index.html, scripts, library substitution, the test API, then the globals of the
// prelude are removed. __mvmzBoot() is called by the runtime (src/js/runtime.c) once the
// optional PC test script has run.
(() => {
  'use strict';
  const I = globalThis.__mvmzI, G = I.G, H = I.H;
  const doc = G.document;

  // ---------------------------------------------------------------- library substitution (DESIGN 5.7)
  // Recognised by file name: the native Effekseer comes in Phase 5; until then effects "load" and
  // end at once. vorbisdecoder.js (Ogg in WebAssembly) is never needed: we play Ogg ourselves.
  const SUBSTITUTES = {
    'effekseer.min.js'() {
      const handle = () => ({ exists: false, stop() {}, setLocation() {}, setRotation() {}, setScale() {}, setSpeed() {},
        setAllColor() {}, setTargetLocation() {}, setPaused() {}, setShown() {}, setMatrix() {}, setDynamicInput() {}, setRandomSeed() {} });
      const context = () => ({
        init() { return true; }, setRestorationOfStatesFlag() {}, update() {}, beginUpdate() {}, endUpdate() {}, updateHandle() {},
        draw() {}, beginDraw() {}, endDraw() {}, drawHandle() {}, setProjectionMatrix() {}, setCameraMatrix() {},
        setProjectionPerspective() {}, setProjectionOrthographic() {}, setCameraLookAt() {}, stopAll() {}, releaseEffect() {},
        loadEffect(path, scale, onload) { const e = { isLoaded: false }; G.setTimeout(() => { e.isLoaded = true; if (onload) onload(); }, 0); return e; },
        play() { return handle(); }, setResourceLoader() {}, getRestorationOfStatesFlag() { return false; },
      });
      G.effekseer = { initRuntime(path, onload) { G.setTimeout(() => onload && onload(), 0); }, createContext: context,
        releaseContext() {}, setImageCrossOrigin() {}, isMinimumRequirementMet: () => true };
      I.logOnce('subst:effekseer', 'libsubst: effekseer.min.js replaced (effects are not shown until Phase 5)');
    },
    'vorbisdecoder.js'() {
      G.VorbisDecoder = class VorbisDecoder {
        constructor(context, decodeHandler, errorHandler) { this.errorHandler = errorHandler; }
        send() { if (this.errorHandler) G.setTimeout(this.errorHandler, 0); }
        destroy() {}
      };
      I.logOnce('subst:vorbis', 'libsubst: vorbisdecoder.js replaced (Ogg is decoded natively)');
    },
    // stbvorbis.js / stbvorbis_stream.js (Hajime Hoshi, krmbn0576; used by AudioStreaming.js):
    // Ogg Vorbis in WebAssembly inside a Worker. Same API on the native decoder: the input is
    // collected until eof, then handed back as planar Float32Array chunks, one per task.
    'stbvorbis_stream.js'() { substStbvorbis(); },
    'stbvorbis.js'() { substStbvorbis(); },
    'stbvorbis_stream_asm.js'() { substStbvorbis(); },
  };
  function substStbvorbis() {
    if (G.stbvorbis && G.stbvorbis._mvmz) return;
    const A = I.H.audio, CHUNK = 32768;
    function decodeStream(out) {
      const parts = [];
      let size = 0, ended = false;
      const emit = (r) => { try { out(r); } catch (e) { I.reportError(e); } };
      return (input) => {
        if (ended || !input) return;
        if (!input.eof) {
          let d = input.data;
          if (d instanceof ArrayBuffer) d = new Uint8Array(d);
          else if (ArrayBuffer.isView(d)) d = new Uint8Array(d.buffer, d.byteOffset, d.byteLength);
          else return;
          parts.push(d.slice()); size += d.length;
          return;
        }
        ended = true;
        const all = new Uint8Array(size);
        let o = 0;
        for (const p of parts) { all.set(p, o); o += p.length; }
        parts.length = 0;
        const v = A.vorbisOpen(all);
        if (!v) { G.setTimeout(() => emit({ data: null, sampleRate: 0, eof: false, error: 'not an Ogg Vorbis stream' }), 0); return; }
        const rate = A.vorbisInfo(v)[1];
        // each chunk is decoded on a worker thread; the next read starts when one arrives
        const got = (data) => {
          if (!data) { emit({ data: null, sampleRate: 0, eof: true, error: null }); return; }
          emit({ data, sampleRate: rate, eof: false, error: null });
          A.vorbisReadAsync(v, CHUNK, got);
        };
        A.vorbisReadAsync(v, CHUNK, got);
      };
    }
    G.stbvorbis = {
      _mvmz: true, decodeStream,
      decode(buf, out) { const f = decodeStream(out); f({ data: buf, eof: false }); f({ data: null, eof: true }); },
    };
    I.logOnce('subst:stbvorbis', 'libsubst: stbvorbis replaced (Ogg is decoded natively)');
  }

  // ---------------------------------------------------------------- scripts
  const JS_TYPES = /^(|text\/javascript|application\/javascript|application\/x-javascript|text\/ecmascript|application\/ecmascript|javascript)$/i;
  class HTMLScriptElement extends G.HTMLElement {
    constructor() { super('script'); this._src = ''; this.type = ''; this.async = true; this.defer = false; this.charset = ''; this.crossOrigin = null; this.noModule = false; this.integrity = ''; }
    get src() { return this._src ? I.resolveUrl(this._src) : ''; }
    set src(v) { this._src = String(v); }
    get text() { return this.textContent; } set text(v) { this.textContent = v; }
  }
  G.HTMLScriptElement = HTMLScriptElement;
  I.TAGS.script = HTMLScriptElement;

  // Runs one script in the global scope with document.currentScript set. Returns false only if
  // the script could not be fetched: one that throws has loaded (its error is reported).
  function execute(el, url, inline) {
    const prev = doc.currentScript;
    doc.currentScript = el;
    try {
      if (inline !== undefined) { H.evalSource(inline, 'index.html (inline script)'); return true; }
      const name = url.split(/[?#]/)[0].split('/').pop().toLowerCase();
      if (SUBSTITUTES[name]) { SUBSTITUTES[name](); return true; }
      const f = I.fileOf(url);
      if (!f || f.rel === null) {
        if (url.startsWith('blob:') || url.startsWith('data:')) {
          const bytes = I.readBytes(url);
          if (!bytes) return false;
          H.evalSource(I.utf8(bytes), url);
          return true;
        }
        I.log('script outside the game folder not loaded: ' + url);
        return false;
      }
      return H.evalScript(f.rel) !== 1;
    } finally {
      doc.currentScript = prev;
    }
  }
  function runnable(el) {
    if (el.type === 'module') { I.logOnce('script:module', 'scripts: type="module" is not supported'); return false; }
    return JS_TYPES.test(String(el.type || '').trim());
  }
  // A script element added by the game: external ones load as a task, in insertion order, then
  // fire load/error; inline ones run at once (as in a browser).
  I.onConnect.set('SCRIPT', (el) => {
    if (el._started) return;
    el._started = true;
    if (!runnable(el)) return;
    if (!el._src) { const t = el.textContent; if (t.trim()) execute(el, '', t); return; }
    const url = el.src;
    I.queueTask(() => {
      const ok = execute(el, url);
      I.fire(el, ok ? 'load' : 'error');
    });
  });

  // ---------------------------------------------------------------- index.html
  // A small parser for what index.html files hold: head/body elements with attributes, inline
  // <script>/<style> text. Parser-inserted scripts run during the parse, in order.
  const ATTR_RE = /([^\s=/>]+)(?:\s*=\s*(?:"([^"]*)"|'([^']*)'|([^\s>]+)))?/g;
  const VOID = new Set(['meta', 'link', 'br', 'img', 'input', 'hr', 'base', 'col', 'embed', 'source', 'track', 'wbr', 'area', 'param']);
  const RAW = new Set(['script', 'style', 'textarea', 'title']);
  function attrsOf(s) {
    const r = [];
    let m;
    ATTR_RE.lastIndex = 0;
    while ((m = ATTR_RE.exec(s))) r.push([m[1].toLowerCase(), m[2] ?? m[3] ?? m[4] ?? '']);
    return r;
  }
  function parseDocument(html) {
    let cur = doc.head, i = 0;
    const stack = [];
    const tagRe = /<!--[\s\S]*?-->|<!DOCTYPE[^>]*>|<\/\s*([a-zA-Z][\w-]*)\s*>|<([a-zA-Z][\w-]*)((?:\s+[^\s=/>]+(?:\s*=\s*(?:"[^"]*"|'[^']*'|[^\s>]+))?)*)\s*\/?>/gi;
    let m;
    while ((m = tagRe.exec(html))) {
      const text = html.slice(i, m.index);
      if (text.trim() && cur !== doc.head) cur.appendChild(doc.createTextNode(text));
      i = tagRe.lastIndex;
      if (m[1]) {   // end tag
        const t = m[1].toLowerCase();
        while (stack.length && stack[stack.length - 1].localName !== t) stack.pop();
        if (stack.length) stack.pop();
        cur = stack.length ? stack[stack.length - 1] : t === 'head' ? doc.body : cur === doc.head ? doc.head : doc.body;
        continue;
      }
      if (!m[2]) continue;   // comment, doctype
      const tag = m[2].toLowerCase();
      const attrs = attrsOf(m[3] || '');
      if (tag === 'html') { for (const [k, v] of attrs) doc.documentElement.setAttribute(k, v); continue; }
      if (tag === 'head') { cur = doc.head; continue; }
      if (tag === 'body') { for (const [k, v] of attrs) doc.body.setAttribute(k, v); cur = doc.body; stack.length = 0; continue; }
      let inner = '';
      if (RAW.has(tag)) {
        const end = html.toLowerCase().indexOf('</' + tag, i);
        inner = end < 0 ? html.slice(i) : html.slice(i, end);
        i = end < 0 ? html.length : html.indexOf('>', end) + 1;
        tagRe.lastIndex = i;
      }
      if (tag === 'title') { const t = doc.head.getElementsByTagName('title')[0]; if (t) t.textContent = inner.trim(); doc.title = inner.trim(); continue; }
      const el = doc.createElement(tag);
      for (const [k, v] of attrs) el.setAttribute(k, v);
      if (tag === 'script') {
        el._started = true;   // the parser runs it, not the insertion hook
        if (attrs.some(([k]) => k === 'src')) el._src = attrs.find(([k]) => k === 'src')[1]; else el.textContent = inner;
        cur.appendChild(el);
        if (runnable(el)) {
          const ok = el._src ? execute(el, el.src) : execute(el, '', inner);
          if (el._src) I.fire(el, ok ? 'load' : 'error');
        }
        continue;
      }
      if (tag === 'style') { el.textContent = inner; cur.appendChild(el); continue; }
      if (tag === 'link' && /stylesheet/i.test(el.getAttribute('rel') || '')) {
        // fonts declared in a CSS file (MV: fonts/gamefont.css)
        const href = el.getAttribute('href');
        cur.appendChild(el);
        const bytes = href ? I.readBytes(I.resolveUrl(href)) : null;
        if (bytes && I.onCssText) {
          // url() in the CSS is relative to the CSS file
          const base = I.resolveUrl(href);
          I.onCssText(I.utf8(bytes).replace(/url\(\s*(['"]?)([^'")]+)\1\s*\)/g, (_, q, u) => 'url(' + I.resolveUrl(u, base) + ')'));
        }
        continue;
      }
      if (RAW.has(tag)) el.textContent = inner;
      cur.appendChild(el);
      if (!VOID.has(tag) && !RAW.has(tag) && !/\/\s*>$/.test(m[0])) { stack.push(el); cur = el; }
    }
  }

  // the load event: once the parse is done and no script added meanwhile is still pending
  function finishLoading() {
    doc.readyState = 'interactive';
    I.fire(doc, 'readystatechange');
    I.dispatch(doc, new G.Event('DOMContentLoaded', { bubbles: true }));
    // scripts the page added during the parse delay 'load' (they are tasks queued before this one)
    I.queueTask(() => {
      doc.readyState = 'complete';
      I.fire(doc, 'readystatechange');
      I.fire(G, 'load');
      I.fire(G, 'pageshow', { persisted: false });
      I.fire(G, 'focus');
    });
  }

  G.__mvmzBoot = function () {
    delete G.__mvmzBoot;
    const html = H.readFile('index.html', true);
    if (html == null) throw new Error('index.html not found');
    parseDocument(html);
    finishLoading();
  };

  // ---------------------------------------------------------------- test API (PC test driver)
  // A test script (mvmz --test file.js) runs before index.html and drives the game through this.
  G.__mvmzTest = {
    frame: 0,
    log: (s) => H.log('[test] ' + s),
    shot: (name) => H.shot(name),
    exit: (code) => { I.flushStorage(); H.exit(code | 0); },
    key: (k, type) => I.key(k, type),
    // a key press: down now, up `frames` frames later (default 4)
    press(k, frames) { I.key(k, 'down'); this.after(frames || 4, () => I.key(k, 'up')); },
    mouse: (type, x, y) => I.mouse(type, x, y),
    // the mixer's counters and output peaks since the last call (src/audio/audio_js.c)
    audioStats: () => H.audio.stats(),
    gc: () => H.gc(),
    // real milliseconds (performance.now() is virtual under --virtual-clock)
    realNow: () => H.realNow(),
    sampleReport: (name) => H.sampleReport(String(name)),   // MVMZ_SAMPLE: log the profile since the last report
    // ms spent inside WebGL methods so far (only with MVMZ_GL_TIME=1)
    glTime: () => H.glTime(),
    setGamepad: (index, state) => I.setGamepad(index, 'Wireless Controller (STANDARD GAMEPAD)', state),
    // fn(frame) after every frame; return true to stop being called
    onFrame(fn) { frameFns.push(fn); },
    after(n, fn) { const at = this.frame + n; frameFns.push((f) => (f >= at ? (fn(f), true) : false)); },
  };
  const frameFns = [];

  // ---------------------------------------------------------------- engine pacing (menu "When behind")
  // MV/MZ run extra game updates when a frame took longer than 1/60 s (catch-up). With a cap
  // (H.maxUpdates(), 0 = the engine's own rule) each rendered frame runs at most that many: heavy
  // scenes stay smooth but run slower. Installed once the first scene runs (plugins are loaded by
  // then, so their own replacements of these methods come first); the cap is read every frame.
  let paced = false;
  function installPacing() {
    const SM = G.SceneManager;
    if (paced || !SM || !SM._scene) return;
    paced = true;
    // MV's lz-string 1.3.x (it has _keyStr; 1.4 has _compress): saves compress natively (identical
    // output; lzstring.c), a plugin's own compressToBase64 is left alone
    const LZ = G.LZString;
    if (LZ && typeof LZ._keyStr === 'string' && typeof LZ._compress !== 'function' && typeof LZ.compressToBase64 === 'function' &&
        /LZString\.compress\(/.test(String(LZ.compressToBase64))) {
      LZ.compressToBase64 = function compressToBase64(input) { return input == null ? '' : H.lzCompressToBase64(String(input)); };
    }
    // Scene_Map.terminate snaps and blurs the screen for a menu's background before every scene
    // change but a battle, map transfers included, where the next map never shows it (a menu
    // opened later takes its own snapshot when the map ends). The snapshot reads the screen back
    // and blurs it on the CPU: ~70 ms of a transfer frame on the PC, several hundred on the PS4.
    if (typeof SM.snapForBackground === 'function' && typeof G.Scene_Map === 'function') {
      const snapForBackground = SM.snapForBackground;
      SM.snapForBackground = function () {
        if (this._nextScene && this._nextScene.constructor === G.Scene_Map && this._backgroundBitmap) return;
        return snapForBackground.apply(this, arguments);
      };
    }
    if (typeof SM.changeScene === 'function') {
      // MV and MZ change scenes only once the old scene's fade has finished; after a fade-out
      // (_fadeSign -1: map transfers, battle start and end) the screen stays black while the new
      // scene loads, so a collection then is not seen (the runtime may collect at frame end)
      const changeScene = SM.changeScene;
      SM.changeScene = function () {
        const faded = !!(this._nextScene && this._scene && this._scene._fadeSign === -1 && !this.isCurrentSceneBusy());
        const r = changeScene.apply(this, arguments);
        if (faded && this._scene !== null && !this._nextScene) H.sceneFaded();
        return r;
      };
    }
    if (typeof SM.determineRepeatNumber === 'function') {   // MZ
      const repeat = SM.determineRepeatNumber;
      SM.determineRepeatNumber = function (deltaTime) {
        const n = repeat.call(this, deltaTime), m = H.maxUpdates();
        return m > 0 && n > m ? m : n;
      };
    } else if (typeof SM.updateMain === 'function' && '_accumulator' in SM) {   // MV
      const updateMain = SM.updateMain;
      SM.updateMain = function () {
        const m = H.maxUpdates();
        if (m > 0 && typeof this._getTimeInMsWithoutMobileSafari === 'function' && this._deltaTime > 0) {
          // move the frame's start so the accumulator gets at most m updates (+ half a step)
          const now = this._getTimeInMsWithoutMobileSafari();
          const limit = this._deltaTime * (m + 0.5);
          if (this._accumulator + Math.min((now - this._currentTime) / 1000, 0.25) > limit)
            this._currentTime = now - Math.max(0, limit - this._accumulator) * 1000;
        }
        return updateMain.apply(this, arguments);
      };
    }
  }

  H.setAfterFrame((frame) => {
    if (!paced) installPacing();
    G.__mvmzTest.frame = frame + 1;
    for (const fn of frameFns.slice()) {
      let done = false;
      try { done = fn(frame + 1) === true; } catch (e) { I.reportError(e); done = true; }
      if (done) frameFns.splice(frameFns.indexOf(fn), 1);
    }
  });

  // the prelude's globals go; its closures keep what they need
  delete G.__mvmz;
  delete G.__mvmzI;
})();
