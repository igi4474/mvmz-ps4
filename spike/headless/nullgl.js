// Headless spike: a WebGL 1 context that draws nothing but answers like a real one, so PIXI 4/5,
// pixi-tilemap and Effekseer run their full JS paths. Shaders are "compiled" by parsing their
// attribute/uniform declarations, which PIXI reads back through getActiveAttrib/getActiveUniform.
// Counts calls, draws and uploaded pixels in __stats.
(() => {
  'use strict';
  const G = globalThis, C = G.__WEBGL1.consts, stats = G.__stats;
  const TYPES = {
    float: C.FLOAT, vec2: C.FLOAT_VEC2, vec3: C.FLOAT_VEC3, vec4: C.FLOAT_VEC4, int: C.INT, ivec2: C.INT_VEC2,
    ivec3: C.INT_VEC3, ivec4: C.INT_VEC4, bool: C.BOOL, bvec2: C.BOOL_VEC2, bvec3: C.BOOL_VEC3, bvec4: C.BOOL_VEC4,
    mat2: C.FLOAT_MAT2, mat3: C.FLOAT_MAT3, mat4: C.FLOAT_MAT4, sampler2D: C.SAMPLER_2D, samplerCube: C.SAMPLER_CUBE,
  };
  class WebGLObject {}
  for (const n of ['WebGLBuffer', 'WebGLTexture', 'WebGLFramebuffer', 'WebGLRenderbuffer', 'WebGLShader', 'WebGLProgram', 'WebGLUniformLocation', 'WebGLVertexArrayObjectOES'])
    G[n] = class extends WebGLObject {};
  G.WebGLActiveInfo = class { constructor(name, size, type) { this.name = name; this.size = size; this.type = type; } };
  G.WebGLShaderPrecisionFormat = class { constructor() { this.rangeMin = 127; this.rangeMax = 127; this.precision = 23; } };

  function parseDecls(src, kind) {
    const defs = {};
    src = src.replace(/\/\*[\s\S]*?\*\//g, '').replace(/\/\/.*$/gm, '');
    src.replace(/^\s*#\s*define\s+(\w+)\s+(\d+)/gm, (_, k, v) => { defs[k] = +v; });
    const out = [];
    const re = new RegExp('\\b' + kind + '\\s+(?:(?:lowp|mediump|highp)\\s+)?(\\w+)\\s+([^;]+);', 'g');
    let m;
    while ((m = re.exec(src))) {
      const type = TYPES[m[1]];
      if (type === undefined) continue;
      for (const part of m[2].split(',')) {
        const d = /^\s*(\w+)\s*(?:\[\s*(\w+)\s*\])?\s*$/.exec(part);
        if (!d) continue;
        const size = d[2] === undefined ? 1 : (/^\d+$/.test(d[2]) ? +d[2] : defs[d[2]] || 1);
        out.push({ name: d[1], type, size, array: d[2] !== undefined });
      }
    }
    return out;
  }

  const EXT = {
    OES_vertex_array_object: () => ({
      VERTEX_ARRAY_BINDING_OES: 0x85b5,
      createVertexArrayOES() { stats.gl++; return new G.WebGLVertexArrayObjectOES(); },
      deleteVertexArrayOES() { stats.gl++; },
      isVertexArrayOES() { return true; },
      bindVertexArrayOES() { stats.gl++; },
    }),
    WEBGL_lose_context: (gl) => ({ loseContext() { gl._lost = true; }, restoreContext() { gl._lost = false; } }),
    OES_element_index_uint: () => ({}),
    OES_standard_derivatives: () => ({ FRAGMENT_SHADER_DERIVATIVE_HINT_OES: 0x8b8b }),
    EXT_blend_minmax: () => ({ MIN_EXT: 0x8007, MAX_EXT: 0x8008 }),
    ANGLE_instanced_arrays: () => ({ VERTEX_ATTRIB_ARRAY_DIVISOR_ANGLE: 0x88fe, drawArraysInstancedANGLE() { stats.gl++; stats.draws++; }, drawElementsInstancedANGLE() { stats.gl++; stats.draws++; }, vertexAttribDivisorANGLE() { stats.gl++; } }),
  };

  class WebGLRenderingContext {
    constructor(canvas, attrs) {
      this.canvas = canvas; this._attrs = attrs; this._lost = false; this._ext = {};
      this._viewport = new Int32Array([0, 0, canvas.width, canvas.height]);
      this._program = null;
    }
    get drawingBufferWidth() { return this.canvas.width; }
    get drawingBufferHeight() { return this.canvas.height; }
    isContextLost() { return this._lost; }
    getContextAttributes() {
      const a = this._attrs;
      return { alpha: a.alpha !== false, antialias: false, depth: a.depth !== false, stencil: true, premultipliedAlpha: a.premultipliedAlpha !== false,
        preserveDrawingBuffer: !!a.preserveDrawingBuffer, failIfMajorPerformanceCaveat: !!a.failIfMajorPerformanceCaveat, powerPreference: 'default', desynchronized: false };
    }
    getSupportedExtensions() { return Object.keys(EXT); }
    getExtension(name) { stats.gl++; if (!EXT[name]) return null; return this._ext[name] || (this._ext[name] = EXT[name](this)); }
    getError() { return 0; }
    getParameter(p) {
      stats.gl++;
      switch (p) {
        case C.MAX_TEXTURE_IMAGE_UNITS: case C.MAX_VERTEX_TEXTURE_IMAGE_UNITS: return 16;
        case C.MAX_COMBINED_TEXTURE_IMAGE_UNITS: return 32;
        case C.MAX_TEXTURE_SIZE: case C.MAX_RENDERBUFFER_SIZE: case C.MAX_CUBE_MAP_TEXTURE_SIZE: return 8192;
        case C.MAX_VIEWPORT_DIMS: return new Int32Array([8192, 8192]);
        case C.MAX_VERTEX_ATTRIBS: return 16;
        case C.MAX_VERTEX_UNIFORM_VECTORS: return 256;
        case C.MAX_FRAGMENT_UNIFORM_VECTORS: return 224;
        case C.MAX_VARYING_VECTORS: return 15;
        case C.VERSION: return 'WebGL 1.0 (OpenGL ES 2.0 headless spike)';
        case C.SHADING_LANGUAGE_VERSION: return 'WebGL GLSL ES 1.0';
        case C.VENDOR: return 'mvmz-ps4'; case C.RENDERER: return 'null';
        case C.ALIASED_LINE_WIDTH_RANGE: case C.ALIASED_POINT_SIZE_RANGE: return new Float32Array([1, 1]);
        case C.VIEWPORT: return this._viewport;
        case C.CURRENT_PROGRAM: return this._program;
        case C.UNPACK_ALIGNMENT: case C.PACK_ALIGNMENT: return 4;
        case C.SAMPLES: return 0;
        case C.STENCIL_BITS: return 8; case C.DEPTH_BITS: return 24;
        case C.RED_BITS: case C.GREEN_BITS: case C.BLUE_BITS: case C.ALPHA_BITS: return 8;
      }
      return null;
    }
    getShaderPrecisionFormat() { return new G.WebGLShaderPrecisionFormat(); }
    createShader(type) { stats.gl++; const s = new G.WebGLShader(); s._type = type; s._src = ''; return s; }
    shaderSource(s, src) { stats.gl++; s._src = String(src); }
    getShaderSource(s) { return s._src; }
    compileShader() { stats.gl++; }
    getShaderParameter(s, p) { stats.gl++; if (p === C.SHADER_TYPE) return s._type; if (p === C.DELETE_STATUS) return false; return true; }
    getShaderInfoLog() { return ''; }
    createProgram() { stats.gl++; const p = new G.WebGLProgram(); p._shaders = []; p._bound = {}; p._attribs = []; p._uniforms = []; p._locs = new Map(); return p; }
    attachShader(p, s) { stats.gl++; p._shaders.push(s); }
    detachShader(p, s) { stats.gl++; }
    bindAttribLocation(p, i, name) { stats.gl++; p._bound[name] = i; }
    linkProgram(p) {
      stats.gl++;
      const vs = p._shaders.find((s) => s._type === C.VERTEX_SHADER), fs = p._shaders.find((s) => s._type === C.FRAGMENT_SHADER);
      const attribs = vs ? parseDecls(vs._src, 'attribute') : [];
      const used = new Set(Object.values(p._bound)); let next = 0;
      p._attribs = attribs.map((a) => {
        let loc = p._bound[a.name];
        if (loc === undefined) { while (used.has(next)) next++; loc = next++; }
        return Object.assign(a, { loc });
      });
      const seen = new Set(); p._uniforms = [];
      for (const u of [...(vs ? parseDecls(vs._src, 'uniform') : []), ...(fs ? parseDecls(fs._src, 'uniform') : [])])
        if (!seen.has(u.name)) { seen.add(u.name); p._uniforms.push(u); }
      if (vs && fs && G.__host.checkProgram) G.__host.checkProgram(vs._src, fs._src);
    }
    getProgramParameter(p, n) {
      stats.gl++;
      if (n === C.ACTIVE_ATTRIBUTES) return p._attribs.length;
      if (n === C.ACTIVE_UNIFORMS) return p._uniforms.length;
      if (n === C.ATTACHED_SHADERS) return p._shaders.length;
      if (n === C.DELETE_STATUS) return false;
      return true;   // LINK_STATUS, VALIDATE_STATUS
    }
    getProgramInfoLog() { return ''; }
    getActiveAttrib(p, i) { stats.gl++; const a = p._attribs[i]; return a ? new G.WebGLActiveInfo(a.name, a.size, a.type) : null; }
    getActiveUniform(p, i) { stats.gl++; const u = p._uniforms[i]; return u ? new G.WebGLActiveInfo(u.array ? u.name + '[0]' : u.name, u.size, u.type) : null; }
    getAttribLocation(p, name) { stats.gl++; const a = p._attribs.find((x) => x.name === name); return a ? a.loc : -1; }
    getUniformLocation(p, name) {
      stats.gl++;
      let l = p._locs.get(name);
      if (l === undefined) {
        const base = name.replace(/\[\d+\]$/, '');
        l = p._uniforms.some((u) => u.name === base) ? new G.WebGLUniformLocation() : null;
        p._locs.set(name, l);
      }
      return l;
    }
    getUniform() { return 0; }
    useProgram(p) { stats.gl++; this._program = p; }
    checkFramebufferStatus() { stats.gl++; return C.FRAMEBUFFER_COMPLETE; }
    viewport(x, y, w, h) { stats.gl++; this._viewport = new Int32Array([x, y, w, h]); }
    drawArrays() { stats.gl++; stats.draws++; }
    drawElements() { stats.gl++; stats.draws++; }
    texImage2D(t, l, ifmt, a, b, c, d, e, f) {
      stats.gl++;
      if (arguments.length >= 9) { if (f) stats.uploadPx += a * b; }
      else if (c && c.width) stats.uploadPx += c.width * c.height;
    }
    texSubImage2D(t, l, x, y, a, b, c, d, e) {
      stats.gl++;
      if (arguments.length >= 9) stats.uploadPx += a * b;
      else if (d && d.width) stats.uploadPx += d.width * d.height;
    }
    readPixels() { stats.gl++; }
    getBufferParameter() { return 0; }
    getTexParameter() { return 0; }
    getRenderbufferParameter() { return 0; }
    getFramebufferAttachmentParameter() { return 0; }
    getVertexAttrib() { return null; }
    getVertexAttribOffset() { return 0; }
    getAttachedShaders(p) { return p._shaders.slice(); }
    isEnabled() { return false; }
  }
  const objs = { createBuffer: 'WebGLBuffer', createTexture: 'WebGLTexture', createFramebuffer: 'WebGLFramebuffer', createRenderbuffer: 'WebGLRenderbuffer' };
  for (const [m, cls] of Object.entries(objs)) WebGLRenderingContext.prototype[m] = function () { stats.gl++; return new G[cls](); };
  for (const m of G.__WEBGL1.methods) {
    if (m in WebGLRenderingContext.prototype) continue;
    if (/^is[A-Z]/.test(m)) WebGLRenderingContext.prototype[m] = function (o) { return !!o; };
    else WebGLRenderingContext.prototype[m] = function () { stats.gl++; };
  }
  for (const [k, v] of Object.entries(C)) { WebGLRenderingContext.prototype[k] = v; WebGLRenderingContext[k] = v; }
  G.WebGLRenderingContext = WebGLRenderingContext;
})();
