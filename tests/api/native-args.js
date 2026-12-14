// Natives that take bytes from an ArrayBuffer: game code runs while the other arguments are
// converted (valueOf, getters) and may free the buffer then (ArrayBuffer.prototype.transfer), or
// pass a buffer too small for what GL reads or writes. Nothing may touch freed or foreign memory:
// the call throws, or does nothing and reports the error as WebGL does (getError).
const detach = (ab) => { if (typeof ab.transfer !== 'function') return false; ab.transfer(0); return true; };
const canDetach = typeof ArrayBuffer.prototype.transfer === 'function';
// a view whose byteOffset getter frees its buffer (the shims read view.byteOffset)
const freeingView = (n) => {
  const u8 = new Uint8Array(n).fill(0x11);
  const ab = u8.buffer;
  Object.defineProperty(u8, 'byteOffset', { value: { valueOf() { detach(ab); return 0; } } });
  return u8;
};

test('zlib: a buffer freed while the offset is read', () => {
  if (!canDetach) return;
  const zlib = require('zlib');
  throws(() => zlib.deflateSync(freeingView(1 << 16)), null, 'deflateSync of a freed buffer');
});

test('crypto: a buffer freed while the offset is read', () => {
  if (!canDetach) return;
  const crypto = require('crypto');
  throws(() => crypto.createHash('sha256').update(freeingView(1 << 16)).digest('hex'), null, 'hash of a freed buffer');
});

test('TextDecoder: a buffer freed while the offset is read', () => {
  if (!canDetach) return;
  let s = 'not run';
  try { s = new TextDecoder().decode(freeingView(1 << 16)); } catch (e) { s = ''; }
  eq(s, '', 'nothing decoded from a freed buffer');
});

test('offsets past 2^63 are refused on both engines, not wrapped to small ones (review finding 7)', () => {
  const zlib = require('zlib'), crypto = require('crypto');
  const fake = (off) => { const u8 = new Uint8Array(16).fill(0x41); Object.defineProperty(u8, 'byteOffset', { value: off }); return u8; };
  for (const off of [2 ** 64, 2 ** 64 + 4096, -(2 ** 64)]) {
    throws(() => zlib.deflateSync(fake(off)), null, 'zlib at offset ' + off);
    throws(() => crypto.createHash('md5').update(fake(off)).digest('hex'), null, 'hash at offset ' + off);
  }
});

function glContext() {
  const cv = document.createElement('canvas'); cv.width = 4; cv.height = 4;
  const gl = cv.getContext('webgl');
  gl.clearColor(1, 0, 0, 1); gl.clear(gl.COLOR_BUFFER_BIT);
  while (gl.getError() !== gl.NO_ERROR) { /* clear */ }
  return gl;
}

test('readPixels: the destination freed while the width is read', () => {
  if (!canDetach) return;
  const gl = glContext();
  const dst = new Uint8Array(4 * 4 * 4);
  const w = { valueOf() { detach(dst.buffer); return 4; } };
  gl.readPixels(0, 0, w, 4, gl.RGBA, gl.UNSIGNED_BYTE, dst);
  eq(dst.length, 0, 'the view is detached');
  eq(gl.getError(), gl.INVALID_OPERATION, 'nothing read into a freed buffer');
});

test('readPixels: rows padded by PACK_ALIGNMENT 8 do not fit', () => {
  const gl = glContext();
  gl.pixelStorei(gl.PACK_ALIGNMENT, 8);
  const dst = new Uint8Array(3 * 4 * 4 + 64);   // 3x4 RGBA needs 3 rows of 16 + 12 = 60 bytes
  gl.readPixels(0, 0, 3, 4, gl.RGBA, gl.UNSIGNED_BYTE, dst.subarray(0, 48));
  eq(gl.getError(), gl.INVALID_OPERATION, 'a 48-byte view for 60 bytes is refused');
  eq(Array.from(dst.subarray(48, 64)).every((v) => v === 0), true, 'nothing written past the view');
  gl.readPixels(0, 0, 3, 4, gl.RGBA, gl.UNSIGNED_BYTE, dst.subarray(0, 60));
  eq(gl.getError(), gl.NO_ERROR, 'a 60-byte view fits');
  eq(Array.from(dst.subarray(0, 4)), [255, 0, 0, 255], 'and is read');
  eq(Array.from(dst.subarray(60, 64)).every((v) => v === 0), true, 'nothing past it');
  gl.pixelStorei(gl.PACK_ALIGNMENT, 4);
});

test('texImage2D / texSubImage2D: a view smaller than the image is refused, not read past', () => {
  const gl = glContext();
  gl.bindTexture(gl.TEXTURE_2D, gl.createTexture());
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, 64, 64, 0, gl.RGBA, gl.UNSIGNED_BYTE, new Uint8Array(4));
  eq(gl.getError(), gl.INVALID_OPERATION, 'texImage2D with 4 bytes for 64x64');
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, 2, 2, 0, gl.RGBA, gl.UNSIGNED_BYTE, new Uint8Array(16));
  eq(gl.getError(), gl.NO_ERROR, 'texImage2D with enough bytes');
  gl.texSubImage2D(gl.TEXTURE_2D, 0, 0, 0, 2, 2, gl.RGBA, gl.UNSIGNED_BYTE, new Uint8Array(15));
  eq(gl.getError(), gl.INVALID_OPERATION, 'texSubImage2D one byte short');
  gl.pixelStorei(gl.UNPACK_ALIGNMENT, 8);   // RGB rows of 3 bytes padded to 8: 8 + 3 = 11 bytes for 1x2... 2x2 RGB: 8 + 6
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGB, 2, 2, 0, gl.RGB, gl.UNSIGNED_BYTE, new Uint8Array(12));
  eq(gl.getError(), gl.INVALID_OPERATION, 'UNPACK_ALIGNMENT padding counted (14 bytes needed)');
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGB, 2, 2, 0, gl.RGB, gl.UNSIGNED_BYTE, new Uint8Array(14));
  eq(gl.getError(), gl.NO_ERROR, '14 bytes fit');
  gl.pixelStorei(gl.UNPACK_ALIGNMENT, 4);
});

test('texImage2D from an image-like source whose size getters free its pixels', () => {
  if (!canDetach) return;
  const gl = glContext();
  gl.bindTexture(gl.TEXTURE_2D, gl.createTexture());
  const data = new Uint8Array(64 * 64 * 4).fill(7);
  const src = { data, get naturalWidth() { detach(data.buffer); return 64; }, naturalHeight: 64 };
  try { gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, src); } catch (e) { /* refused: fine */ }
  ok(true, 'no crash');
});

test('a DataView is a view like any other on both engines (review finding 8)', () => {
  const gl = glContext();
  const tex = gl.createTexture(); gl.bindTexture(gl.TEXTURE_2D, tex);
  const ab = new ArrayBuffer(12); new Uint8Array(ab).set([0, 0, 0, 0, 10, 20, 30, 255, 0, 0, 0, 0]);
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, 1, 1, 0, gl.RGBA, gl.UNSIGNED_BYTE, new DataView(ab, 4, 4));
  eq(gl.getError(), gl.NO_ERROR, 'texImage2D from a DataView');
  const fb = gl.createFramebuffer(); gl.bindFramebuffer(gl.FRAMEBUFFER, fb);
  gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, tex, 0);
  const out = new ArrayBuffer(8);
  gl.readPixels(0, 0, 1, 1, gl.RGBA, gl.UNSIGNED_BYTE, new DataView(out, 2, 4));
  eq(Array.from(new Uint8Array(out)), [0, 0, 10, 20, 30, 255, 0, 0], 'its own range, read and written');
  gl.bindFramebuffer(gl.FRAMEBUFFER, null);
});

test('uniform*fv: an element getter that calls uniform*fv again', () => {
  const gl = glContext();
  const sh = (t, src) => { const o = gl.createShader(t); gl.shaderSource(o, src); gl.compileShader(o); return o; };
  const p = gl.createProgram();
  gl.attachShader(p, sh(gl.VERTEX_SHADER, 'attribute vec2 a; void main(){ gl_Position = vec4(a, 0.0, 1.0); }'));
  gl.attachShader(p, sh(gl.FRAGMENT_SHADER, 'precision mediump float; uniform float u[64]; void main(){ gl_FragColor = vec4(u[0], u[63] * 0.25, 0.0, 1.0); }'));
  gl.bindAttribLocation(p, 0, 'a');
  gl.linkProgram(p); gl.useProgram(p);
  const loc = gl.getUniformLocation(p, 'u');
  const outer = { length: 64 };
  for (let i = 1; i < 64; i++) outer[i] = 2;
  Object.defineProperty(outer, 0, { get() { gl.uniform1fv(loc, { length: 1 << 20 }); gl.uniform1fv(loc, new Array(64).fill(3)); return 1; } });
  gl.uniform1fv(loc, outer);
  eq(gl.getError(), gl.INVALID_VALUE, 'the inner call with 2^20 elements is refused');
  gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer());
  gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([-1, -1, 1, -1, -1, 1, 1, 1]), gl.STATIC_DRAW);
  gl.enableVertexAttribArray(0); gl.vertexAttribPointer(0, 2, gl.FLOAT, false, 0, 0);
  gl.viewport(0, 0, 4, 4); gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
  const px = new Uint8Array(4); gl.readPixels(1, 1, 1, 1, gl.RGBA, gl.UNSIGNED_BYTE, px);
  ok(px[0] === 255 && Math.abs(px[1] - 128) <= 2, 'the outer call\'s values are the ones set: ' + Array.from(px));
  gl.uniform1fv(loc, { length: 1 << 30 });
  eq(gl.getError(), gl.INVALID_VALUE, 'an absurd length is refused');
});

runAfterLoad();
