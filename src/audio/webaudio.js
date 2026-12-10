// Prelude 6/11: Web Audio, a stand-in until Phase 3 (mixer + libvorbis, DESIGN 5.5): plausible
// objects and timing (decodeAudioData reads the Ogg length; sources end on time), no sound.
(() => {
  'use strict';
  const I = globalThis.__mvmzI, G = I.G, H = I.H;
  class AudioParam {
    constructor(v, min, max) { this.value = v; this.defaultValue = v; this.minValue = min ?? -3.4e38; this.maxValue = max ?? 3.4e38; this.automationRate = 'a-rate'; }
    setValueAtTime(v) { this.value = v; return this; }
    linearRampToValueAtTime(v) { this.value = v; return this; }
    exponentialRampToValueAtTime(v) { this.value = v; return this; }
    setTargetAtTime(v) { this.value = v; return this; }
    setValueCurveAtTime(c) { if (c && c.length) this.value = c[c.length - 1]; return this; }
    cancelScheduledValues() { return this; } cancelAndHoldAtTime() { return this; }
  }
  class AudioNode extends G.EventTarget {
    constructor(ctx, ins, outs) { super(); this.context = ctx; this.numberOfInputs = ins ?? 1; this.numberOfOutputs = outs ?? 1; this.channelCount = 2; this.channelCountMode = 'max'; this.channelInterpretation = 'speakers'; }
    connect(n) { return n; } disconnect() {}
  }
  class AudioBuffer {
    constructor(o) {
      this.numberOfChannels = o.numberOfChannels || 1; this.length = o.length >>> 0; this.sampleRate = o.sampleRate;
      this.duration = this.length / this.sampleRate; this._ch = [];
    }
    getChannelData(i) {
      if (i >= this.numberOfChannels) throw new RangeError('channel index out of range');
      return this._ch[i] || (this._ch[i] = new Float32Array(this.length));
    }
    copyToChannel(src, ch, start) { this.getChannelData(ch).set(src, start || 0); }
    copyFromChannel(dst, ch, start) { dst.set(this.getChannelData(ch).subarray(start || 0, (start || 0) + dst.length)); }
  }
  class AudioScheduledSourceNode extends AudioNode {
    constructor(ctx) { super(ctx, 0, 1); this.onended = null; this._t = 0; }
    stop() { if (this._t) { G.clearTimeout(this._t); this._t = 0; I.queueTask(() => I.fire(this, 'ended')); } }
  }
  class AudioBufferSourceNode extends AudioScheduledSourceNode {
    constructor(ctx, o) { super(ctx); this.buffer = (o && o.buffer) || null; this.loop = false; this.loopStart = 0; this.loopEnd = 0; this.playbackRate = new AudioParam(1); this.detune = new AudioParam(0); }
    start(when, offset, dur) {
      if (this.loop || !this.buffer) return;
      const rate = this.playbackRate.value || 1;
      const len = dur !== undefined ? dur : this.buffer.duration - (offset || 0);
      const delay = Math.max(0, (when || 0) - this.context.currentTime);
      this._t = G.setTimeout(() => { this._t = 0; I.fire(this, 'ended'); }, (delay + Math.max(0, len) / rate) * 1000);
    }
  }
  class OscillatorNode extends AudioScheduledSourceNode {
    constructor(ctx) { super(ctx); this.type = 'sine'; this.frequency = new AudioParam(440); this.detune = new AudioParam(0); }
    start() {} setPeriodicWave() {}
  }
  class BaseAudioContext extends G.EventTarget {
    constructor() {
      super(); this.sampleRate = 48000; this.state = 'running'; this.baseLatency = 0.01; this.outputLatency = 0.02;
      this.destination = new AudioNode(this, 1, 0); this.destination.maxChannelCount = 2;
      this.listener = { setPosition() {}, setOrientation() {}, positionX: new AudioParam(0), positionY: new AudioParam(0), positionZ: new AudioParam(0) };
      this._t0 = H.now();
    }
    get currentTime() { return this.state === 'running' ? (H.now() - this._t0) / 1000 : 0; }
    createGain() { const n = new AudioNode(this); n.gain = new AudioParam(1); return n; }
    createPanner() { const n = new AudioNode(this); n.panningModel = 'equalpower'; n.distanceModel = 'inverse'; n.setPosition = () => {}; n.setOrientation = () => {}; for (const k of ['positionX', 'positionY', 'positionZ', 'orientationX', 'orientationY', 'orientationZ']) n[k] = new AudioParam(0); return n; }
    createStereoPanner() { const n = new AudioNode(this); n.pan = new AudioParam(0, -1, 1); return n; }
    createBufferSource() { return new AudioBufferSourceNode(this); }
    createOscillator() { return new OscillatorNode(this); }
    createBuffer(ch, len, rate) { return new AudioBuffer({ numberOfChannels: ch, length: len, sampleRate: rate }); }
    createDynamicsCompressor() { const n = new AudioNode(this); for (const k of ['threshold', 'knee', 'ratio', 'attack', 'release']) n[k] = new AudioParam(0); n.reduction = 0; return n; }
    createBiquadFilter() { const n = new AudioNode(this); n.type = 'lowpass'; for (const k of ['frequency', 'detune', 'Q', 'gain']) n[k] = new AudioParam(0); return n; }
    createConvolver() { const n = new AudioNode(this); n.buffer = null; n.normalize = true; return n; }
    createDelay() { const n = new AudioNode(this); n.delayTime = new AudioParam(0); return n; }
    createAnalyser() { const n = new AudioNode(this); n.fftSize = 2048; n.frequencyBinCount = 1024; n.getByteFrequencyData = () => {}; n.getFloatFrequencyData = () => {}; n.getByteTimeDomainData = () => {}; n.getFloatTimeDomainData = () => {}; return n; }
    createChannelSplitter() { return new AudioNode(this); } createChannelMerger() { return new AudioNode(this); }
    createScriptProcessor() { const n = new AudioNode(this); n.onaudioprocess = null; return n; }
    createWaveShaper() { const n = new AudioNode(this); n.curve = null; n.oversample = 'none'; return n; }
    createPeriodicWave() { return {}; }
    // Length from the Ogg stream's last granule position and the Vorbis header's rate.
    decodeAudioData(buf, ok, err) {
      return new Promise((res, rej) => I.queueTask(() => {
        const fail = () => { const e = new Error('Unable to decode audio data'); e.name = 'EncodingError'; if (err) try { err(e); } catch (x) { I.reportError(x); } rej(e); };
        if (!(buf instanceof ArrayBuffer)) { fail(); return; }
        const b = new Uint8Array(buf); let gp = 0, rate = 44100, ch = 2;
        for (let i = b.length - 27; i >= 0; i--) if (b[i] === 0x4f && b[i + 1] === 0x67 && b[i + 2] === 0x67 && b[i + 3] === 0x53) { const dv = new DataView(buf, i + 6, 8); gp = dv.getUint32(0, true) + dv.getUint32(4, true) * 4294967296; break; }
        for (let i = 0; i + 16 < Math.min(b.length, 4096); i++) if (b[i] === 1 && b[i + 1] === 0x76 && b[i + 2] === 0x6f && b[i + 3] === 0x72) { ch = b[i + 11] || 2; rate = new DataView(buf, i + 12, 4).getUint32(0, true); break; }
        if (!gp || gp > 1e10) { fail(); return; }
        const ab = new AudioBuffer({ numberOfChannels: ch, length: gp, sampleRate: rate });
        if (ok) try { ok(ab); } catch (x) { I.reportError(x); }
        res(ab);
      }));
    }
  }
  class AudioContext extends BaseAudioContext {
    constructor() { super(); I.logOnce('audio', 'audio: Web Audio is a silent stand-in until Phase 3'); }
    resume() { this.state = 'running'; I.fire(this, 'statechange'); return Promise.resolve(); }
    suspend() { this.state = 'suspended'; I.fire(this, 'statechange'); return Promise.resolve(); }
    close() { this.state = 'closed'; I.fire(this, 'statechange'); return Promise.resolve(); }
    getOutputTimestamp() { return { contextTime: this.currentTime, performanceTime: H.now() }; }
  }
  class OfflineAudioContext extends BaseAudioContext {
    constructor(ch, len, rate) { super(); this.length = len; this.sampleRate = rate || 44100; }
    startRendering() { return Promise.resolve(new AudioBuffer({ numberOfChannels: 2, length: this.length, sampleRate: this.sampleRate })); }
  }
  Object.assign(G, { AudioContext, webkitAudioContext: AudioContext, OfflineAudioContext, BaseAudioContext, AudioBuffer, AudioNode, AudioParam, AudioBufferSourceNode, OscillatorNode });
  G.GainNode = class GainNode extends AudioNode { constructor(c) { super(c); this.gain = new AudioParam(1); } };
})();
