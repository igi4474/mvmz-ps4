// Synthetic page exercising the same API families as MV/MZ, for tracer self-tests.
var SceneManager = { _scene: { constructor: { name: 'Scene_Map' } } };
var Utils = { RPGMAKER_NAME: 'SELFTEST', RPGMAKER_VERSION: '0' };
var isNw = typeof require === 'function' && typeof process === 'object';
var AC = window.AudioContext || window.webkitAudioContext;
var ac = new AC();
var gain = ac.createGain(); gain.connect(ac.destination); gain.gain.value = 0.5;
var canvas = document.createElement('canvas'); canvas.width = 816; canvas.height = 624; document.body.appendChild(canvas);
var gl = canvas.getContext('webgl', { alpha: false, antialias: false, premultipliedAlpha: true, stencil: true });
gl.getExtension('OES_vertex_array_object'); gl.getExtension('ANGLE_instanced_arrays');
var vs = gl.createShader(gl.VERTEX_SHADER); gl.shaderSource(vs, 'attribute vec2 p; varying vec2 v; void main(){ v=p; gl_Position=vec4(p,0.,1.); }'); gl.compileShader(vs);
var fs = gl.createShader(gl.FRAGMENT_SHADER); gl.shaderSource(fs, 'precision mediump float; varying vec2 v; uniform sampler2D s; void main(){ gl_FragColor=texture2D(s,v); }'); gl.compileShader(fs);
var prog = gl.createProgram(); gl.attachShader(prog, vs); gl.attachShader(prog, fs); gl.linkProgram(prog); gl.useProgram(prog);
var buf = gl.createBuffer(); gl.bindBuffer(gl.ARRAY_BUFFER, buf); gl.bufferData(gl.ARRAY_BUFFER, new Float32Array([0,0,1,0,0,1]), gl.STATIC_DRAW);
gl.enableVertexAttribArray(0); gl.vertexAttribPointer(0, 2, gl.FLOAT, false, 0, 0);
var tex = gl.createTexture(); gl.bindTexture(gl.TEXTURE_2D, tex);
gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR);
var c2 = document.createElement('canvas'); c2.width = 256; c2.height = 64; var ctx = c2.getContext('2d');
var img = new Image(); img.src = 'img/pictures/Red.png';
img.onload = function () { gl.pixelStorei(gl.UNPACK_PREMULTIPLY_ALPHA_WEBGL, true); gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, img); };
var xhr = new XMLHttpRequest(); xhr.open('GET', 'data/System.json'); xhr.overrideMimeType('application/json');
xhr.onload = function () { window.$dataSystem = JSON.parse(xhr.responseText); }; xhr.send();
var x2 = new XMLHttpRequest(); x2.open('GET', 'audio/se/missing.m4a'); x2.responseType = 'arraybuffer'; x2.send();
localStorage.setItem('RPG File1', 'abc');
if (isNw) {
  var fsm = require('fs'), path = require('path');
  var dir = path.join(path.dirname(process.mainModule.filename), 'save/');
  if (!fsm.existsSync(dir)) fsm.mkdirSync(dir);
  fsm.writeFileSync(dir + 'file1.rpgsave', 'hello', { encoding: 'utf8' });
  window.__selftestRead = fsm.readFileSync(dir + 'file1.rpgsave', { encoding: 'utf8' });
  nw.Window.get().on('close', function () {});
  try { require('crypto').createHash('md5'); } catch (e) { window.__selftestCrypto = e.message; }
}
var n = 1.5; n.toLocaleString(); 'a'.localeCompare('b');
document.addEventListener('keydown', function (e) { window.__lastKey = e.keyCode; });
// feature probes (must show up as "missing ...")
if (window.webkitRequestAnimationFrame) {}
if (typeof someUndefinedGlobal === 'undefined') {}
if ('ontouchstart' in window) {}
if (canvas.msRequestFullscreen) {}
var frame = 0;
function loop(t) {
  frame++;
  ctx.clearRect(0, 0, 256, 64); ctx.font = '28px GameFont, sans-serif'; ctx.fillStyle = 'rgba(255,255,255,1)';
  ctx.textBaseline = 'alphabetic'; ctx.fillText('Frame ' + frame + ' 漢字', 4, 40, 240); ctx.measureText('abc');
  gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, c2);
  gl.clearColor(0, 0, 0, 1); gl.clear(gl.COLOR_BUFFER_BIT); gl.drawArrays(gl.TRIANGLES, 0, 3);
  var pads = navigator.getGamepads(); if (pads[0]) { pads[0].buttons[0].pressed; pads[0].axes; }
  requestAnimationFrame(loop);
}
requestAnimationFrame(loop);
