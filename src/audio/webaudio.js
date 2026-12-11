// Prelude 6/11: Web Audio (DESIGN 5.5) on the native mixer (src/audio/mixer.c, host.audio), and
// <audio> elements played through it. Nodes the mixer does not model (filters, compressors,
// analysers, delays...) pass their input through unchanged and say so once in the log.
(() => {
  'use strict';
  const I = globalThis.__mvmzI, G = I.G, A = I.H.audio;
  const T_SOURCE = 1, T_GAIN = 2, T_PANNER = 3, T_STEREO = 4, T_PASS = 5;
  const domError = (name, msg) => { const D = G.DOMException; return D ? new D(msg, name) : Object.assign(new Error(msg), { name }); };
  let nextId = 1;
  const playing = new Map();   // id -> started source node (kept alive until it ends)
  A.setEndedHandler((ids) => {
    for (const id of ids) {
      const n = playing.get(id);
      if (n) { playing.delete(id); n._onEnded(); }
    }
  });

  // ---------------------------------------------------------------- AudioParam
  // Backed by a mixer parameter (node handle + index), or a plain value for nodes the mixer
  // does not model.
  class AudioParam {
    constructor(node, index, def, min, max, rate) {
      this._n = node; this._i = index; this._v = def;
      this.defaultValue = def; this.minValue = min ?? -3.4028234663852886e38; this.maxValue = max ?? 3.4028234663852886e38;
      this.automationRate = rate || 'a-rate';
    }
    get value() { return this._n ? A.paramValue(this._n._h, this._i) : this._v; }
    set value(v) {
      v = +v;
      if (!isFinite(v)) throw new TypeError("Failed to set the 'value' property on 'AudioParam': The provided float value is non-finite.");
      if (this._n) A.paramSet(this._n._h, this._i, v); else this._v = v;
    }
    _ev(type, t, v, tc) {
      v = +v; t = +t;
      if (!isFinite(v) || !isFinite(t)) throw new TypeError('The provided value is non-finite.');
      if (t < 0) throw new RangeError('Time must be non-negative.');
      if (this._n) A.param(this._n._h, this._i, type, t, v, tc || 0); else this._v = v;
      return this;
    }
    setValueAtTime(v, t) { return this._ev(0, t, v); }
    linearRampToValueAtTime(v, t) { return this._ev(1, t, v); }
    exponentialRampToValueAtTime(v, t) {
      if (+v === 0) throw new RangeError("Failed to execute 'exponentialRampToValueAtTime' on 'AudioParam': The float target value provided (0) should not be in the range (-1.40130e-45, 1.40130e-45).");
      return this._ev(2, t, v);
    }
    setTargetAtTime(v, t, tc) { return this._ev(3, t, v, +tc); }
    setValueCurveAtTime(curve, t, dur) {
      const n = curve ? curve.length : 0;
      if (n < 2) throw domError('InvalidStateError', 'The curve must have at least 2 values.');
      this._ev(0, t, curve[0]);
      for (let i = 1; i < n; i++) this._ev(1, +t + dur * i / (n - 1), curve[i]);
      return this;
    }
    cancelScheduledValues(t) { if (this._n) A.cancel(this._n._h, this._i, +t); return this; }
    cancelAndHoldAtTime(t) {
      const v = this.value;
      this.cancelScheduledValues(t);
      return this._ev(0, Math.max(+t, 0), v);
    }
  }

  // ---------------------------------------------------------------- nodes
  class AudioNode extends G.EventTarget {
    constructor(ctx, type, ins, outs, what) {
      super();
      this.context = ctx; this.numberOfInputs = ins; this.numberOfOutputs = outs;
      this.channelCount = 2; this.channelCountMode = 'max'; this.channelInterpretation = 'speakers';
      this._id = nextId++;
      this._h = type === 'dest' ? A.destination() : A.node(type, this._id);
      if (what) I.logOnce('audio:node:' + what, 'audio: ' + what + ' passes its input through unchanged');
    }
    connect(dest, output, input) {
      if (dest instanceof AudioNode) {
        if (dest.context !== this.context && !(dest.context instanceof BaseAudioContext)) throw domError('InvalidAccessError', 'Cannot connect to an AudioNode belonging to a different audio context.');
        A.connect(this._h, dest._h);
        return dest;
      }
      if (dest instanceof AudioParam) { I.logOnce('audio:param-connect', 'audio: connecting a node to an AudioParam is ignored'); return undefined; }
      throw new TypeError("Failed to execute 'connect' on 'AudioNode': Overload resolution failed.");
    }
    disconnect(dest) {
      if (dest instanceof AudioNode) A.disconnect(this._h, dest._h);
      else if (!(dest instanceof AudioParam)) A.disconnect(this._h, null);
    }
  }
  class AudioDestinationNode extends AudioNode {
    constructor(ctx) { super(ctx, 'dest', 1, 0); this.maxChannelCount = 2; this.channelCountMode = 'explicit'; }
  }
  class GainNode extends AudioNode {
    constructor(ctx, o) { super(ctx, T_GAIN, 1, 1); this.gain = new AudioParam(this, 0, 1); if (o && o.gain !== undefined) this.gain.value = o.gain; }
  }
  class PannerNode extends AudioNode {
    constructor(ctx, o) {
      super(ctx, T_PANNER, 1, 1);
      this.channelCount = 2; this.channelCountMode = 'clamped-max';
      this.positionX = new AudioParam(this, 0, 0); this.positionY = new AudioParam(this, 1, 0); this.positionZ = new AudioParam(this, 2, 0);
      this.orientationX = new AudioParam(null, 0, 1); this.orientationY = new AudioParam(null, 0, 0); this.orientationZ = new AudioParam(null, 0, 0);
      this._model = 'HRTF'; this.distanceModel = 'inverse'; this.refDistance = 1; this.maxDistance = 10000; this.rolloffFactor = 1;
      this.coneInnerAngle = 360; this.coneOuterAngle = 360; this.coneOuterGain = 0;
      if (o) for (const k of ['panningModel', 'distanceModel', 'refDistance', 'maxDistance', 'rolloffFactor']) if (o[k] !== undefined) this[k] = o[k];
    }
    get panningModel() { return this._model; }
    set panningModel(v) {
      if (v !== 'equalpower' && v !== 'HRTF') return;
      if (v === 'HRTF') I.logOnce('audio:hrtf', 'audio: HRTF panning is played as equal-power');
      this._model = v;
    }
    setPosition(x, y, z) { this.positionX.value = x; this.positionY.value = y; this.positionZ.value = z; }
    setOrientation() {}
    setVelocity() {}
  }
  class StereoPannerNode extends AudioNode {
    constructor(ctx, o) { super(ctx, T_STEREO, 1, 1); this.channelCountMode = 'clamped-max'; this.pan = new AudioParam(this, 0, 0, -1, 1); if (o && o.pan !== undefined) this.pan.value = o.pan; }
  }
  class AudioScheduledSourceNode extends AudioNode {
    constructor(ctx, type) { super(ctx, type, 0, 1); this.onended = null; this._started = false; this._done = false; }
    _onEnded() { if (this._done) return; this._done = true; I.fire(this, 'ended'); }
  }
  class AudioBufferSourceNode extends AudioScheduledSourceNode {
    constructor(ctx, o) {
      super(ctx, T_SOURCE);
      this._buffer = null; this._loop = false; this._ls = 0; this._le = 0;
      this.playbackRate = new AudioParam(this, 0, 1, undefined, undefined, 'k-rate');
      this.detune = new AudioParam(this, 1, 0, undefined, undefined, 'k-rate');
      if (o) {
        if (o.buffer) this.buffer = o.buffer;
        if (o.loop !== undefined) this.loop = o.loop;
        if (o.loopStart !== undefined) this.loopStart = o.loopStart;
        if (o.loopEnd !== undefined) this.loopEnd = o.loopEnd;
        if (o.playbackRate !== undefined) this.playbackRate.value = o.playbackRate;
      }
    }
    get buffer() { return this._buffer; }
    set buffer(b) {
      if (b !== null && !(b instanceof AudioBuffer)) throw new TypeError("Failed to set the 'buffer' property on 'AudioBufferSourceNode': The provided value is not of type 'AudioBuffer'.");
      this._buffer = b;
      if (this._started) A.setBuffer(this._h, b ? b._native() : null);
    }
    _loopSync() { A.setLoop(this._h, this._loop, this._ls, this._le); }
    get loop() { return this._loop; } set loop(v) { this._loop = !!v; this._loopSync(); }
    get loopStart() { return this._ls; } set loopStart(v) { v = +v; if (isFinite(v)) { this._ls = v; this._loopSync(); } }
    get loopEnd() { return this._le; } set loopEnd(v) { v = +v; if (isFinite(v)) { this._le = v; this._loopSync(); } }
    start(when, offset, duration) {
      if (this._started) throw domError('InvalidStateError', "Failed to execute 'start' on 'AudioBufferSourceNode': cannot call start more than once.");
      when = when === undefined ? 0 : +when; offset = offset === undefined ? 0 : +offset;
      if (when < 0 || offset < 0 || (duration !== undefined && +duration < 0)) throw new RangeError("Failed to execute 'start' on 'AudioBufferSourceNode': The start time, offset and duration must be non-negative.");
      this._started = true;
      A.setBuffer(this._h, this._buffer ? this._buffer._native() : null);
      this._loopSync();
      A.start(this._h, when, offset, duration === undefined ? -1 : +duration);
      playing.set(this._id, this);
    }
    stop(when) {
      if (!this._started) throw domError('InvalidStateError', "Failed to execute 'stop' on 'AudioScheduledSourceNode': cannot call stop without calling start first.");
      when = when === undefined ? 0 : +when;
      if (when < 0) throw new RangeError("Failed to execute 'stop' on 'AudioScheduledSourceNode': The stop time must be non-negative.");
      A.stop(this._h, when);
    }
  }
  // Oscillators are silent (no game measured uses them); they end when stopped.
  class OscillatorNode extends AudioScheduledSourceNode {
    constructor(ctx) { super(ctx, T_PASS); this.type = 'sine'; this.frequency = new AudioParam(null, 0, 440); this.detune = new AudioParam(null, 0, 0); I.logOnce('audio:osc', 'audio: oscillators are silent'); }
    start() { if (this._started) throw domError('InvalidStateError', 'cannot call start more than once.'); this._started = true; }
    stop(when) {
      const delay = Math.max(0, (+when || 0) - this.context.currentTime) * 1000;
      G.setTimeout(() => this._onEnded(), delay);
    }
    setPeriodicWave() {}
  }
  class ConstantSourceNode extends AudioScheduledSourceNode {
    constructor(ctx) { super(ctx, T_PASS); this.offset = new AudioParam(null, 0, 1); }
    start() { this._started = true; }
    stop(when) { G.setTimeout(() => this._onEnded(), Math.max(0, (+when || 0) - this.context.currentTime) * 1000); }
  }
  const passNode = (what, init) => class extends AudioNode {
    constructor(ctx) { super(ctx, T_PASS, 1, 1, what); if (init) init(this); }
  };
  const BiquadFilterNode = passNode('BiquadFilterNode', (n) => { n.type = 'lowpass'; n.frequency = new AudioParam(null, 0, 350); n.detune = new AudioParam(null, 0, 0); n.Q = new AudioParam(null, 0, 1); n.gain = new AudioParam(null, 0, 0); n.getFrequencyResponse = () => {}; });
  const DynamicsCompressorNode = passNode('DynamicsCompressorNode', (n) => { n.threshold = new AudioParam(null, 0, -24); n.knee = new AudioParam(null, 0, 30); n.ratio = new AudioParam(null, 0, 12); n.attack = new AudioParam(null, 0, 0.003); n.release = new AudioParam(null, 0, 0.25); n.reduction = 0; });
  const ConvolverNode = passNode('ConvolverNode', (n) => { n.buffer = null; n.normalize = true; });
  const DelayNode = passNode('DelayNode', (n) => { n.delayTime = new AudioParam(null, 0, 0); });
  const WaveShaperNode = passNode('WaveShaperNode', (n) => { n.curve = null; n.oversample = 'none'; });
  const ChannelSplitterNode = passNode('');
  const ChannelMergerNode = passNode('');
  const AnalyserNode = passNode('', (n) => {
    n.fftSize = 2048; n.frequencyBinCount = 1024; n.minDecibels = -100; n.maxDecibels = -30; n.smoothingTimeConstant = 0.8;
    n.getByteFrequencyData = (a) => a.fill(0); n.getFloatFrequencyData = (a) => a.fill(-Infinity);
    n.getByteTimeDomainData = (a) => a.fill(128); n.getFloatTimeDomainData = (a) => a.fill(0);
  });
  const ScriptProcessorNode = passNode('ScriptProcessorNode', (n) => { n.onaudioprocess = null; n.bufferSize = 4096; });
  const MediaElementAudioSourceNode = passNode('MediaElementAudioSourceNode');

  // ---------------------------------------------------------------- AudioBuffer
  // Decoded data lives natively (16-bit, or compressed for long sounds). Channel data as
  // Float32Array is made on demand; after getChannelData the native copy is rebuilt at the next
  // start, since the script may have written into the array.
  class AudioBuffer {
    constructor(o) {
      o = o || {};
      const ch = o.numberOfChannels === undefined ? 1 : o.numberOfChannels >>> 0, len = o.length >>> 0, rate = +o.sampleRate;
      if (ch < 1 || ch > 32) throw domError('NotSupportedError', "Failed to construct 'AudioBuffer': The number of channels provided (" + ch + ') is outside the range [1, 32].');
      if (len < 1) throw domError('NotSupportedError', "Failed to construct 'AudioBuffer': The number of frames provided (" + len + ') is less than or equal to the minimum bound (0).');
      if (!(rate >= 3000 && rate <= 768000)) throw domError('NotSupportedError', "Failed to construct 'AudioBuffer': The sample rate provided (" + rate + ') is outside the range [3000, 768000].');
      this.numberOfChannels = ch; this.length = len; this.sampleRate = rate;
      this._d = null; this._ch = null; this._live = false; this._dirty = false;
    }
    static _wrap(d) {
      const [ch, frames, rate] = A.info(d);
      const b = Object.create(AudioBuffer.prototype);
      b.numberOfChannels = ch; b.length = frames; b.sampleRate = rate;
      b._d = d; b._ch = null; b._live = false; b._dirty = false;
      return b;
    }
    get duration() { return this.length / this.sampleRate; }
    _arrays() {
      if (!this._ch) {
        this._ch = [];
        for (let c = 0; c < this.numberOfChannels; c++) this._ch.push(this._d && c < 2 ? A.readChannel(this._d, c) : new Float32Array(this.length));
      }
      return this._ch;
    }
    getChannelData(c) {
      c >>>= 0;
      if (c >= this.numberOfChannels) throw domError('IndexSizeError', "Failed to execute 'getChannelData' on 'AudioBuffer': channel index (" + c + ') exceeds number of channels (' + this.numberOfChannels + ')');
      const a = this._arrays();
      this._live = true; this._dirty = true;
      return a[c];
    }
    copyToChannel(src, c, start) {
      c >>>= 0; start = start >>> 0;
      if (c >= this.numberOfChannels) throw domError('IndexSizeError', 'channel index exceeds number of channels');
      const dst = this._arrays()[c];
      if (start < dst.length) dst.set(src.length > dst.length - start ? src.subarray(0, dst.length - start) : src, start);
      this._dirty = true;
    }
    copyFromChannel(dst, c, start) {
      c >>>= 0; start = start >>> 0;
      if (c >= this.numberOfChannels) throw domError('IndexSizeError', 'channel index exceeds number of channels');
      const s = this._arrays()[c];
      if (start < s.length) dst.set(s.subarray(start, start + Math.min(dst.length, s.length - start)));
    }
    _native() {
      if (this._d && !this._dirty) return this._d;
      const a = this._arrays();
      this._d = A.fromFloat(a.slice(0, 2), this.length, this.sampleRate);
      this._dirty = this._live;   // a live array may still change
      if (!this._live) this._ch = null;   // only copyToChannel wrote: the native copy is enough
      return this._d;
    }
  }

  // ---------------------------------------------------------------- contexts
  class AudioListener {
    constructor() {
      for (const [k, v] of [['positionX', 0], ['positionY', 0], ['positionZ', 0], ['forwardX', 0], ['forwardY', 0], ['forwardZ', -1], ['upX', 0], ['upY', 1], ['upZ', 0]]) this[k] = new AudioParam(null, 0, v);
    }
    setPosition(x, y, z) { if (x || y || z) I.logOnce('audio:listener', 'audio: the listener always sits at the origin'); }
    setOrientation() {}
  }
  class BaseAudioContext extends G.EventTarget {
    constructor(rate) {
      super();
      this._rate = 48000; this._state = 'running'; this.onstatechange = null;
      this.destination = new AudioDestinationNode(this);
      this.listener = new AudioListener();
      this.audioWorklet = { addModule: () => Promise.reject(domError('NotSupportedError', 'AudioWorklet is not supported')) };
      if (rate && rate !== 48000) I.logOnce('audio:rate', 'audio: the context runs at 48000 Hz (asked for ' + rate + ')');
    }
    get sampleRate() { return this._rate; }
    get currentTime() { return A.time(); }
    get state() { return this._state; }
    _setState(s) { if (this._state !== s) { this._state = s; I.queueTask(() => I.fire(this, 'statechange')); } }
    createGain() { return new GainNode(this); }
    createPanner() { return new PannerNode(this); }
    createStereoPanner() { return new StereoPannerNode(this); }
    createBufferSource() { return new AudioBufferSourceNode(this); }
    createOscillator() { return new OscillatorNode(this); }
    createConstantSource() { return new ConstantSourceNode(this); }
    createBuffer(ch, len, rate) { return new AudioBuffer({ numberOfChannels: ch, length: len, sampleRate: rate }); }
    createBiquadFilter() { return new BiquadFilterNode(this); }
    createDynamicsCompressor() { return new DynamicsCompressorNode(this); }
    createConvolver() { return new ConvolverNode(this); }
    createDelay() { return new DelayNode(this); }
    createWaveShaper() { return new WaveShaperNode(this); }
    createAnalyser() { return new AnalyserNode(this); }
    createChannelSplitter() { return new ChannelSplitterNode(this); }
    createChannelMerger() { return new ChannelMergerNode(this); }
    createScriptProcessor() { return new ScriptProcessorNode(this); }
    createMediaElementSource() { return new MediaElementAudioSourceNode(this); }
    createPeriodicWave() { return {}; }
    decodeAudioData(data, ok, err) {
      // decoded on a worker thread (host/workers.h); the result arrives as a task of a later frame
      const p = new Promise((res, rej) => A.decodeAsync(data instanceof ArrayBuffer || ArrayBuffer.isView(data) ? data : null, (d) => {
        if (!d) {
          const e = domError('EncodingError', 'Unable to decode audio data');
          if (err) try { err(e); } catch (x) { I.reportError(x); }
          rej(e);
          return;
        }
        const b = AudioBuffer._wrap(d);
        if (ok) try { ok(b); } catch (x) { I.reportError(x); }
        res(b);
      }));
      if (ok || err) p.catch(() => {});
      return p;
    }
  }
  class AudioContext extends BaseAudioContext {
    constructor(o) { super(o && o.sampleRate); this.baseLatency = 0.01; this.outputLatency = 0.02; }
    resume() { this._setState('running'); return Promise.resolve(); }
    suspend() { this._setState('suspended'); I.logOnce('audio:suspend', 'audio: a suspended context keeps playing (not implemented)'); return Promise.resolve(); }
    close() { this._setState('closed'); return Promise.resolve(); }
    getOutputTimestamp() { return { contextTime: this.currentTime, performanceTime: G.performance.now() }; }
    createMediaStreamDestination() { I.logOnce('audio:stream', 'audio: media streams are not supported'); return new AudioNode(this, T_PASS, 1, 0); }
  }
  class OfflineAudioContext extends BaseAudioContext {
    constructor(ch, len, rate) {
      super();
      const o = typeof ch === 'object' ? ch : { numberOfChannels: ch, length: len, sampleRate: rate };
      this.length = o.length; this._orate = o.sampleRate || 44100; this._och = o.numberOfChannels || 2;
      I.logOnce('audio:offline', 'audio: OfflineAudioContext renders silence');
    }
    get sampleRate() { return this._orate; }
    startRendering() { return Promise.resolve(new AudioBuffer({ numberOfChannels: this._och, length: this.length, sampleRate: this._orate })); }
  }
  Object.assign(G, {
    AudioContext, webkitAudioContext: AudioContext, OfflineAudioContext, BaseAudioContext, AudioBuffer, AudioNode, AudioParam,
    AudioScheduledSourceNode, AudioBufferSourceNode, OscillatorNode, ConstantSourceNode, GainNode, PannerNode, StereoPannerNode,
    AudioDestinationNode, AudioListener, BiquadFilterNode, DynamicsCompressorNode, ConvolverNode, DelayNode, WaveShaperNode,
    AnalyserNode, ChannelSplitterNode, ChannelMergerNode, ScriptProcessorNode, MediaElementAudioSourceNode,
  });

  // ---------------------------------------------------------------- <audio> elements
  // Played through the mixer: element -> its own gain node -> destination. currentTime and
  // ended follow the playing source; volume, muted and loop are applied while it plays.
  let shared = null;
  const ctxFor = () => shared || (shared = new AudioContext());
  const active = new Set();
  let ticker = 0;
  function tick() {
    for (const el of active) {
      const a = el._a;
      if (!a || !a.src) continue;
      syncVolume(el);
      if (el.loop !== a.loop) { a.loop = el.loop; a.src.loop = el.loop; }
      if (el._seekTo !== undefined) { const t = el._seekTo; el._seekTo = undefined; startSource(el, t); continue; }
      const pos = A.position(a.src._h);
      if (pos >= 0) el._ct = pos;
      I.fire(el, 'timeupdate');
    }
    if (!active.size) { G.clearInterval(ticker); ticker = 0; }
  }
  function syncVolume(el) {
    const a = el._a, g = el.muted ? 0 : Math.max(0, Math.min(1, +el.volume || 0));
    if (g !== a.vol) { a.vol = g; a.gain.gain.value = g; }
  }
  function startSource(el, offset) {
    const a = el._a, ctx = ctxFor();
    syncVolume(el);
    if (a.src) { a.src.onended = null; try { a.src.stop(); } catch (_) {} a.src.disconnect(); }
    const s = ctx.createBufferSource();
    s.buffer = a.buf; s.loop = !!el.loop; a.loop = s.loop;
    s.playbackRate.value = +el.playbackRate || 1;
    s.connect(a.gain);
    s.onended = () => {
      if (a.src !== s) return;
      a.src = null; active.delete(el);
      el._ct = el.duration || 0; el.paused = true; el.ended = true;
      I.fire(el, 'pause'); I.fire(el, 'ended');
    };
    s.start(0, Math.max(0, Math.min(offset || 0, a.buf.duration)));
    a.src = s;
    el._ct = offset || 0;
  }
  function loadAudio(el) {
    const url = el._src;
    const bytes = url ? I.readBytes(url) : null;
    const d = bytes ? A.decode(bytes) : null;
    if (!d) {
      el.error = { code: 4, message: 'MEDIA_ELEMENT_ERROR: Format error' };
      el.networkState = 3;
      I.logOnce('audio-el:' + url, 'audio element: cannot play ' + url);
      I.fire(el, 'error');
      return false;
    }
    const ctx = ctxFor();
    const gain = ctx.createGain();
    gain.connect(ctx.destination);
    el._a = { url, buf: AudioBuffer._wrap(d), gain, src: null, vol: -1, loop: null };
    el.duration = el._a.buf.duration; el.readyState = 4; el.networkState = 1;
    for (const t of ['loadstart', 'durationchange', 'loadedmetadata', 'loadeddata', 'canplay', 'canplaythrough']) I.fire(el, t);
    return true;
  }
  I.mediaAudio = {
    load(el) {
      if (el._a && el._a.src) { el._a.src.onended = null; try { el._a.src.stop(); } catch (_) {} }
      if (el._a) { el._a.gain.disconnect(); el._a = null; }
      active.delete(el);
      el.paused = true; el.ended = false; el._ct = 0;
      const url = el._src;
      I.queueTask(() => { if (url === el._src && !el._a && url) loadAudio(el); });
    },
    play(el) {
      return new Promise((res, rej) => I.queueTask(() => {
        if (!el._a && !loadAudio(el)) { rej(domError('NotSupportedError', 'The element has no supported sources.')); return; }
        if (!el.paused) { res(); return; }
        el.paused = false;
        if (el.ended) { el.ended = false; el._ct = 0; }
        startSource(el, el._ct || 0);
        active.add(el);
        if (!ticker) ticker = G.setInterval(tick, 100);
        I.fire(el, 'play'); I.fire(el, 'playing');
        res();
      }));
    },
    pause(el) {
      if (el.paused) return;
      const a = el._a;
      if (a && a.src) {
        const pos = A.position(a.src._h);
        if (pos >= 0) el._ct = pos;
        a.src.onended = null; try { a.src.stop(); } catch (_) {}
        a.src.disconnect(); a.src = null;
      }
      active.delete(el);
      el.paused = true;
      I.fire(el, 'pause');
    },
    seek(el, t) { if (el._a && el._a.src) el._seekTo = t; },
  };
})();
