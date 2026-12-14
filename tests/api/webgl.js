// WebGL behaviour that games depend on, beyond what PixiJS's own use already covers.
function setup(fsrc, w, h) {
  const cv = document.createElement('canvas'); cv.width = w; cv.height = h;
  const gl = cv.getContext('webgl');
  const sh = (t, src) => { const s = gl.createShader(t); gl.shaderSource(s, src); gl.compileShader(s); ok(gl.getShaderParameter(s, gl.COMPILE_STATUS), 'compiles: ' + gl.getShaderInfoLog(s)); return s; };
  const vs = 'attribute vec2 p; varying vec2 uv; void main(){ uv = (p * 0.5 + 0.5) * vec2(' + w + '.0, ' + h + '.0) + vec2(1100.0, 100.0); gl_Position = vec4(p, 0.0, 1.0); }';
  const pr = gl.createProgram(); gl.attachShader(pr, sh(gl.VERTEX_SHADER, vs)); gl.attachShader(pr, sh(gl.FRAGMENT_SHADER, fsrc));
  gl.linkProgram(pr); ok(gl.getProgramParameter(pr, gl.LINK_STATUS), 'links'); gl.useProgram(pr);
  gl.bindBuffer(gl.ARRAY_BUFFER, gl.createBuffer());
  gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([-1, -1, 1, -1, -1, 1, 1, 1]), gl.STATIC_DRAW);
  gl.enableVertexAttribArray(0); gl.vertexAttribPointer(0, 2, gl.FLOAT, false, 0, 0);
  return gl;
}
// VisuStella's MZ tilemap: a mipmapped 2048 texture (mipmaps made while empty), level 0 written
// later, drawn 1:1 by a mediump shader. Desktop Chrome samples level 0; a 16-bit mediump
// coordinate in [0.5, 1) is only one texel precise and picks level 1 (empty) in stripes.
test('mediump texture coordinates are precise enough for 2048 textures', () => {
  const gl = setup('precision mediump float; varying vec2 uv; uniform sampler2D s; void main(){ gl_FragColor = texture2D(s, uv / 2048.0); }', 256, 64);
  gl.bindTexture(gl.TEXTURE_2D, gl.createTexture());
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, 2048, 2048, 0, gl.RGBA, gl.UNSIGNED_BYTE, null);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR_MIPMAP_LINEAR);
  gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
  gl.generateMipmap(gl.TEXTURE_2D);
  gl.texSubImage2D(gl.TEXTURE_2D, 0, 1024, 0, 1024, 1024, gl.RGBA, gl.UNSIGNED_BYTE, new Uint8Array(1024 * 1024 * 4).fill(255));
  gl.viewport(0, 0, 256, 64); gl.clearColor(0, 0, 0, 1); gl.clear(gl.COLOR_BUFFER_BIT);
  gl.drawArrays(gl.TRIANGLE_STRIP, 0, 4);
  const px = new Uint8Array(256 * 64 * 4);
  gl.readPixels(0, 0, 256, 64, gl.RGBA, gl.UNSIGNED_BYTE, px);
  let dark = 0;
  for (let i = 0; i < px.length; i += 4) if (px[i] < 250) dark++;
  eq(dark, 0, 'pixels not sampled from level 0');
});
test('getShaderPrecisionFormat matches what shaders get', () => {
  const gl = document.createElement('canvas').getContext('webgl');
  const m = gl.getShaderPrecisionFormat(gl.FRAGMENT_SHADER, gl.MEDIUM_FLOAT), hi = gl.getShaderPrecisionFormat(gl.FRAGMENT_SHADER, gl.HIGH_FLOAT);
  ok(hi.precision >= 23, 'highp float is 32-bit');
  eq([m.rangeMin, m.rangeMax, m.precision], [hi.rangeMin, hi.rangeMax, hi.precision], 'mediump reported as run');
});
// Img/Alpha.png, straight alpha: (200,100,50,1), (10,20,30,0), (255,0,0,128)
const loadImg = (src) => new Promise((res, rej) => { const i = new Image(); i.onload = () => res(i); i.onerror = rej; i.src = src; });
function texturePixels(gl, src, premul) {
  const t = gl.createTexture(); gl.bindTexture(gl.TEXTURE_2D, t);
  gl.pixelStorei(gl.UNPACK_PREMULTIPLY_ALPHA_WEBGL, premul);
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, src);
  gl.pixelStorei(gl.UNPACK_PREMULTIPLY_ALPHA_WEBGL, false);
  const fb = gl.createFramebuffer(); gl.bindFramebuffer(gl.FRAMEBUFFER, fb);
  gl.framebufferTexture2D(gl.FRAMEBUFFER, gl.COLOR_ATTACHMENT0, gl.TEXTURE_2D, t, 0);
  const px = new Uint8Array(3 * 4); gl.readPixels(0, 0, 3, 1, gl.RGBA, gl.UNSIGNED_BYTE, px);
  gl.bindFramebuffer(gl.FRAMEBUFFER, null);
  return Array.from(px);
}
test('images upload unchanged with UNPACK_PREMULTIPLY_ALPHA off (review finding 5)', async () => {
  const img = await loadImg('img/alpha.png');
  const gl = document.createElement('canvas').getContext('webgl');
  eq(texturePixels(gl, img, false), [200, 100, 50, 1, 10, 20, 30, 0, 255, 0, 0, 128], 'straight, as decoded');
  eq(texturePixels(gl, img, true), [1, 0, 0, 1, 0, 0, 0, 0, 128, 0, 0, 128], 'premultiplied on request');
  const bmp = await createImageBitmap(new Blob([await (await fetch('img/alpha.png')).arrayBuffer()]));
  eq(texturePixels(gl, bmp, false), [200, 100, 50, 1, 10, 20, 30, 0, 255, 0, 0, 128], 'ImageBitmap from a Blob too');
});
test('Canvas 2D draws such images premultiplied, and follows a src change', async () => {
  const img = await loadImg('img/alpha.png');
  const g = document.createElement('canvas').getContext('2d');
  g.canvas.width = 3; g.canvas.height = 1;
  g.drawImage(img, 0, 0); g.drawImage(img, 0, 0);   // the second draw uses the cached copy
  const d = Array.from(g.getImageData(0, 0, 3, 1).data);
  eq(d.slice(8), [255, 0, 0, 192], 'alpha 128 drawn twice (source-over)');
  eq(d.slice(4, 8), [0, 0, 0, 0], 'alpha 0 stays empty');
  await new Promise((res) => { img.onload = res; img.src = 'img/red.png'; });
  g.clearRect(0, 0, 3, 1); g.drawImage(img, 0, 0);
  eq(Array.from(g.getImageData(0, 0, 1, 1).data), [255, 0, 0, 255], 'the new image, not the cached copy of the old one');
  const gl = document.createElement('canvas').getContext('webgl');
  eq(texturePixels(gl, await loadImg('img/alpha.png'), false).slice(0, 4), [200, 100, 50, 1], 'a canvas draw leaves the pixels straight');
});
// A context nobody references is collected, with what it holds: its canvas, its bound objects and
// the extensions it handed out (review finding 5: on JSC these were kept alive forever).
test('a dropped WebGL context is collected', async () => {
  const T = __mvmzTest;
  const refs = [];
  (() => {
    for (let i = 0; i < 3; i++) {
      const cv = document.createElement('canvas'); cv.width = 16; cv.height = 16;
      const gl = cv.getContext('webgl');
      const vao = gl.getExtension('OES_vertex_array_object');
      const va = vao.createVertexArrayOES(); vao.bindVertexArrayOES(va);
      const tex = gl.createTexture(); gl.bindTexture(gl.TEXTURE_2D, tex);
      const buf = gl.createBuffer(); gl.bindBuffer(gl.ARRAY_BUFFER, buf);
      const pr = gl.createProgram(); gl.useProgram(pr);
      refs.push(new WeakRef(gl), new WeakRef(cv), new WeakRef(vao), new WeakRef(tex), new WeakRef(buf));
    }
  })();
  for (let i = 0; i < 3; i++) { await frames(2); T.gc(); }
  const alive = refs.filter((r) => r.deref() !== undefined).length;
  eq(alive, 0, 'contexts, canvases, extensions and bound objects still alive');
});

runAfterLoad();
