// Headless spike stand-in for js/libs/vorbisdecoder.js (stb_vorbis compiled to WebAssembly).
// MZ only uses it when the browser cannot play Ogg; ours can (the runtime decodes with libvorbis).
class VorbisDecoder {
  constructor(context, decodeHandler, errorHandler) { this.errorHandler = errorHandler; }
  send() { if (this.errorHandler) setTimeout(this.errorHandler, 0); }
  destroy() {}
}
