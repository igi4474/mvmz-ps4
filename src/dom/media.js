// Prelude 4/11: <img> (decoded natively, pixels for WebGL in __rgba/__w/__h), <audio>/<video>.
// Video does not play yet (DESIGN 5.11): a video reports loaded, then ended, so games skip it.
(() => {
  'use strict';
  const I = globalThis.__mvmzI, G = I.G, H = I.H;
  const ownBuffer = (b) => (b.byteOffset === 0 && b.byteLength === b.buffer.byteLength ? b.buffer : b.slice().buffer);

  class HTMLImageElement extends G.HTMLElement {
    constructor(w, h) {
      super('img');
      this._src = ''; this._w = w === undefined ? 0 : w >>> 0; this._h = h === undefined ? 0 : h >>> 0;
      this.naturalWidth = 0; this.naturalHeight = 0; this.complete = true;
      this.crossOrigin = null; this.decoding = 'auto'; this.loading = 'eager'; this.alt = ''; this._seq = 0;
    }
    get width() { return this._w || this.naturalWidth; } set width(v) { this._w = v >>> 0; }
    get height() { return this._h || this.naturalHeight; } set height(v) { this._h = v >>> 0; }
    get currentSrc() { return this._src; }
    get src() { return this._src; }
    set src(v) {
      v = String(v);
      this._src = v ? I.resolveUrl(v) : '';
      this.complete = false;
      const seq = ++this._seq;
      this.__rgba = null; this.__pm = null; this.__w = 0; this.__h = 0; this.__premul = false;   // straight; __pm: Canvas 2D's premultiplied copy
      if (!v) { this.complete = true; return; }
      const url = this._src;
      // read now (a later frame), decode on a worker thread: a scene with many big images no
      // longer stalls the game thread for the whole decode
      I.queueTask(() => {
        if (seq !== this._seq) return;   // src changed meanwhile
        const bytes = I.readBytes(url);
        const finish = (img) => {
          if (seq !== this._seq) return;
          this.complete = true;
          if (!img) {
            this.naturalWidth = this.naturalHeight = 0;
            if (!bytes) I.logOnce('img:' + url, 'image: cannot load ' + url);
            I.fire(this, 'error');
            return;
          }
          this.__rgba = img.rgba; this.__w = img.width; this.__h = img.height;
          this.naturalWidth = img.width; this.naturalHeight = img.height;
          I.fire(this, 'load');
        };
        if (bytes) H.decodeImageAsync(ownBuffer(bytes), finish);
        else finish(null);
      });
    }
    decode() {
      return new Promise((res, rej) => {
        if (this.complete && this.naturalWidth) { res(); return; }
        const ok = () => { off(); res(); }, bad = () => { off(); const e = new Error('The source image cannot be decoded.'); e.name = 'EncodingError'; rej(e); };
        const off = () => { this.removeEventListener('load', ok); this.removeEventListener('error', bad); };
        this.addEventListener('load', ok); this.addEventListener('error', bad);
      });
    }
  }
  G.HTMLImageElement = HTMLImageElement; G.Image = HTMLImageElement; I.TAGS.img = HTMLImageElement;

  G.ImageBitmap = class ImageBitmap { close() { this.__rgba = null; this.__pm = null; } };
  G.createImageBitmap = function createImageBitmap(src) {
    return new Promise((res, rej) => I.queueTask(() => {
      let img = null;
      if (src instanceof G.Blob) { img = H.decodeImage(ownBuffer(src._bytes)); if (img) img.premul = false; }
      else if (src && src.__rgba) img = { rgba: src.__rgba.slice(0), width: src.__w, height: src.__h, premul: !!src.__premul };
      if (!img) { rej(new Error('createImageBitmap: unsupported source')); return; }
      const b = new G.ImageBitmap();
      b.__premul = img.premul !== false; b.__rgba = img.rgba; b.__w = b.width = img.width; b.__h = b.height = img.height;
      res(b);
    }));
  };

  class HTMLMediaElement extends G.HTMLElement {
    constructor(tag) {
      super(tag);
      this._src = ''; this.volume = 1; this.muted = false; this.paused = true; this.ended = false;
      this._ct = 0; this.duration = NaN; this.loop = false; this.autoplay = false;
      this.preload = 'auto'; this.playbackRate = 1; this.readyState = 0; this.networkState = 0; this.error = null;
    }
    canPlayType(t) { return /ogg/i.test(t) ? 'probably' : /webm/i.test(t) && this.tagName === 'VIDEO' ? 'maybe' : ''; }
    get src() { return this._src; }
    set src(v) { this._src = v ? I.resolveUrl(String(v)) : ''; if (this._src) this.load(); }
    get currentTime() { return this._ct; }
    set currentTime(v) {
      v = +v;
      if (!isFinite(v)) return;
      this._ct = Math.max(0, v);
      if (this.tagName === 'AUDIO' && I.mediaAudio) I.mediaAudio.seek(this, this._ct);
    }
    load() {
      if (this.tagName === 'AUDIO' && I.mediaAudio) { I.mediaAudio.load(this); return; }
      const url = this._src;
      I.queueTask(() => {
        if (url !== this._src) return;
        this.readyState = 4; this.duration = this.tagName === 'VIDEO' ? 0.05 : 0;
        for (const t of ['loadstart', 'durationchange', 'loadedmetadata', 'loadeddata', 'canplay', 'canplaythrough']) I.fire(this, t);
      });
    }
    play() {
      if (this.tagName === 'AUDIO' && I.mediaAudio) return I.mediaAudio.play(this);
      I.logOnce('media:' + this.tagName, 'video: playback is not implemented yet, reported as finished');
      this.paused = false; this.ended = false;
      I.fire(this, 'play');
      G.setTimeout(() => { this.paused = true; this.ended = true; I.fire(this, 'ended'); }, 50);
      return Promise.resolve();
    }
    pause() {
      if (this.tagName === 'AUDIO' && I.mediaAudio) { I.mediaAudio.pause(this); return; }
      if (!this.paused) { this.paused = true; I.fire(this, 'pause'); }
    }
    addTextTrack() { return { addCue() {}, mode: 'disabled' }; }
  }
  G.HTMLMediaElement = HTMLMediaElement;
  G.HTMLVideoElement = class HTMLVideoElement extends HTMLMediaElement { constructor() { super('video'); this.videoWidth = 0; this.videoHeight = 0; this.playsInline = false; } };
  G.HTMLAudioElement = class HTMLAudioElement extends HTMLMediaElement { constructor(src) { super('audio'); if (src) this.src = src; } };
  G.Audio = G.HTMLAudioElement;
  I.TAGS.video = G.HTMLVideoElement; I.TAGS.audio = G.HTMLAudioElement;
})();
