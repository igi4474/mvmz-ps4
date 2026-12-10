// Prelude 2/11: a small DOM. Elements keep their tree, attributes, style and listeners; nothing is
// laid out or painted (the game draws everything into its canvas). The canvas element's
// getContext is wired in webgl.js and canvas2d.js; images and media in media.js; scripts in boot.js.
(() => {
  'use strict';
  const I = globalThis.__mvmzI, G = I.G, H = I.H;

  // ---------------------------------------------------------------- style and class lists
  const camel = (p) => p.replace(/-([a-z])/g, (_, c) => c.toUpperCase());
  const kebab = (p) => p.replace(/[A-Z]/g, (c) => '-' + c.toLowerCase());
  class CSSStyleDeclaration {
    setProperty(k, v) { this[camel(String(k))] = v == null ? '' : String(v); }
    getPropertyValue(k) { const v = this[camel(String(k))]; return v == null ? '' : String(v); }
    removeProperty(k) { const c = camel(String(k)), v = this[c]; delete this[c]; return v == null ? '' : String(v); }
    get cssText() { return Object.keys(this).map((k) => kebab(k) + ': ' + this[k] + ';').join(' '); }
    set cssText(t) {
      for (const k of Object.keys(this)) delete this[k];
      for (const d of String(t).split(';')) { const i = d.indexOf(':'); if (i > 0) this[camel(d.slice(0, i).trim())] = d.slice(i + 1).trim(); }
    }
  }
  G.CSSStyleDeclaration = CSSStyleDeclaration;
  class DOMTokenList {
    constructor(el) { this._el = el; }
    get _list() { return this._el.className.split(/\s+/).filter(Boolean); }
    get length() { return this._list.length; }
    item(i) { return this._list[i] ?? null; }
    contains(c) { return this._list.includes(String(c)); }
    add(...cs) { const l = this._list; for (const c of cs) if (!l.includes(String(c))) l.push(String(c)); this._el.className = l.join(' '); }
    remove(...cs) { this._el.className = this._list.filter((c) => !cs.map(String).includes(c)).join(' '); }
    toggle(c, force) { const has = this.contains(c); if (force === true || (force === undefined && !has)) { this.add(c); return true; } this.remove(c); return false; }
    replace(a, b) { if (!this.contains(a)) return false; this._el.className = this._list.map((c) => (c === a ? String(b) : c)).join(' '); return true; }
    toString() { return this._el.className; }
    forEach(fn, t) { this._list.forEach(fn, t); }
    [Symbol.iterator]() { return this._list[Symbol.iterator](); }
  }

  // ---------------------------------------------------------------- selectors
  // Compound selectors (tag, #id, .class, [attr], [attr=v]), descendant combinators and comma
  // lists: what games and plugins were seen to use.
  const selCache = new Map();
  function parseSelector(sel) {
    let r = selCache.get(sel);
    if (r) return r;
    r = String(sel).split(',').map((s) => s.trim().split(/\s+/).map((part) => {
      const c = { tag: null, id: null, classes: [], attrs: [] };
      const re = /([a-zA-Z][\w-]*|\*)|#([\w-]+)|\.([\w-]+)|\[([\w-]+)(?:([~^$*|]?=)["']?([^"'\]]*)["']?)?\]/g;
      let m;
      while ((m = re.exec(part))) {
        if (m[1]) c.tag = m[1] === '*' ? null : m[1].toUpperCase();
        else if (m[2]) c.id = m[2];
        else if (m[3]) c.classes.push(m[3]);
        else if (m[4]) c.attrs.push([m[4], m[5], m[6]]);
      }
      return c;
    }));
    selCache.set(sel, r);
    return r;
  }
  function matchCompound(el, c) {
    if (el.nodeType !== 1) return false;
    if (c.tag && el.tagName !== c.tag) return false;
    if (c.id && el.id !== c.id) return false;
    for (const k of c.classes) if (!el.classList.contains(k)) return false;
    for (const [a, op, v] of c.attrs) {
      const x = el.getAttribute(a);
      if (x === null) return false;
      if (op === '=' && x !== v) return false;
      if (op === '^=' && !x.startsWith(v)) return false;
      if (op === '$=' && !x.endsWith(v)) return false;
      if (op === '*=' && !x.includes(v)) return false;
    }
    return true;
  }
  function matches(el, sel) {
    return parseSelector(sel).some((chain) => {
      if (!matchCompound(el, chain[chain.length - 1])) return false;
      let n = el.parentNode;
      for (let i = chain.length - 2; i >= 0; i--) {
        while (n && !matchCompound(n, chain[i])) n = n.parentNode;
        if (!n) return false;
        n = n.parentNode;
      }
      return true;
    });
  }
  function walk(root, fn) {
    for (const c of root.childNodes) { if (fn(c) === true) return true; if (walk(c, fn) === true) return true; }
    return false;
  }
  const listOf = (a) => { a.item = (i) => a[i] || null; return a; };

  // ---------------------------------------------------------------- nodes
  class Node extends G.EventTarget {
    constructor(name, type) {
      super();
      this.nodeName = name; this.nodeType = type; this.childNodes = []; this.parentNode = null;
      this.ownerDocument = G.document || null;
    }
    get parentElement() { return this.parentNode && this.parentNode.nodeType === 1 ? this.parentNode : null; }
    get firstChild() { return this.childNodes[0] || null; }
    get lastChild() { return this.childNodes[this.childNodes.length - 1] || null; }
    get nextSibling() { const p = this.parentNode; return p ? p.childNodes[p.childNodes.indexOf(this) + 1] || null : null; }
    get previousSibling() { const p = this.parentNode; return p ? p.childNodes[p.childNodes.indexOf(this) - 1] || null : null; }
    get isConnected() { for (let n = this; n; n = n.parentNode) if (n.nodeType === 9) return true; return false; }
    hasChildNodes() { return this.childNodes.length > 0; }
    appendChild(c) { return this.insertBefore(c, null); }
    insertBefore(c, ref) {
      if (!c || typeof c !== 'object') throw new TypeError("Failed to execute 'insertBefore' on 'Node': parameter 1 is not of type 'Node'.");
      if (c.nodeType === 11) { for (const k of c.childNodes.slice()) this.insertBefore(k, ref); return c; }
      if (c.parentNode) c.parentNode.removeChild(c);
      const i = ref ? this.childNodes.indexOf(ref) : -1;
      if (i >= 0) this.childNodes.splice(i, 0, c); else this.childNodes.push(c);
      c.parentNode = this;
      if (this.isConnected) connectTree(c);
      return c;
    }
    removeChild(c) {
      const i = this.childNodes.indexOf(c);
      if (i < 0) throw new Error("Failed to execute 'removeChild' on 'Node': The node to be removed is not a child of this node.");
      this.childNodes.splice(i, 1); c.parentNode = null;
      return c;
    }
    replaceChild(n, old) { this.insertBefore(n, old); return this.removeChild(old); }
    remove() { if (this.parentNode) this.parentNode.removeChild(this); }
    contains(n) { for (; n; n = n.parentNode) if (n === this) return true; return false; }
    cloneNode(deep) {
      const c = this.nodeType === 3 ? G.document.createTextNode(this.data) : G.document.createElement(this.tagName);
      if (this.nodeType === 1) { Object.assign(c._attrs, this._attrs); c.id = this.id; c.className = this.className; Object.assign(c.style, this.style); }
      if (deep) for (const k of this.childNodes) c.appendChild(k.cloneNode(true));
      return c;
    }
    get textContent() { return this.childNodes.map((c) => c.textContent).join(''); }
    set textContent(v) { this.childNodes.length = 0; if (v !== '' && v != null) this.appendChild(G.document.createTextNode(String(v))); }
  }
  Node.ELEMENT_NODE = 1; Node.TEXT_NODE = 3; Node.DOCUMENT_NODE = 9; Node.DOCUMENT_FRAGMENT_NODE = 11;
  G.Node = Node;
  // hook: elements that do something when they enter the document (scripts in boot.js)
  I.onConnect = new Map();   // tagName -> fn(el)
  function connectTree(n) {
    const f = n.nodeType === 1 && I.onConnect.get(n.tagName);
    if (f) f(n);
    for (const c of n.childNodes.slice()) connectTree(c);
  }

  class Text extends Node {
    constructor(data) { super('#text', 3); this.data = data == null ? '' : String(data); }
    get nodeValue() { return this.data; } set nodeValue(v) { this.data = String(v); }
    get textContent() { return this.data; } set textContent(v) { this.data = String(v); }
    get length() { return this.data.length; }
  }
  G.Text = Text;
  class Comment extends Text { constructor(d) { super(d); this.nodeName = '#comment'; this.nodeType = 8; } get textContent() { return ''; } }
  G.Comment = Comment;
  class DocumentFragment extends Node {
    constructor() { super('#document-fragment', 11); }
    querySelector(s) { return Element.prototype.querySelector.call(this, s); }
    querySelectorAll(s) { return Element.prototype.querySelectorAll.call(this, s); }
    getElementById(id) { let r = null; walk(this, (n) => (n.id === id ? (r = n, true) : false)); return r; }
  }
  G.DocumentFragment = DocumentFragment;

  const escapeHtml = (s) => String(s).replace(/&/g, '&amp;').replace(/</g, '&lt;').replace(/>/g, '&gt;');
  const unescapeHtml = (s) => String(s).replace(/&lt;/g, '<').replace(/&gt;/g, '>').replace(/&quot;/g, '"').replace(/&#39;/g, "'").replace(/&nbsp;/g, ' ').replace(/&amp;/g, '&');

  class Element extends Node {
    constructor(tag) {
      super(String(tag).toUpperCase(), 1);
      this.tagName = this.nodeName; this.localName = String(tag).toLowerCase();
      this._attrs = Object.create(null); this.id = ''; this.className = '';
      this.style = new CSSStyleDeclaration(); this.dataset = {};
      this.hidden = false; this.tabIndex = -1; this.title = '';
      this.scrollTop = 0; this.scrollLeft = 0;
    }
    get classList() { return this._classList || (this._classList = new DOMTokenList(this)); }
    get children() { return listOf(this.childNodes.filter((c) => c.nodeType === 1)); }
    get childElementCount() { return this.children.length; }
    get firstElementChild() { return this.children[0] || null; }
    get lastElementChild() { const c = this.children; return c[c.length - 1] || null; }
    get nextElementSibling() { let n = this.nextSibling; while (n && n.nodeType !== 1) n = n.nextSibling; return n; }
    get previousElementSibling() { let n = this.previousSibling; while (n && n.nodeType !== 1) n = n.previousSibling; return n; }
    setAttribute(k, v) {
      k = String(k).toLowerCase(); v = String(v); this._attrs[k] = v;
      if (k === 'id') this.id = v; else if (k === 'class') this.className = v;
      else if (k === 'style') this.style.cssText = v;
      else if (k.startsWith('data-')) this.dataset[camel(k.slice(5))] = v;
      else if (k in this && typeof this[k] !== 'function' && k !== 'innerHTML') { try { this[k] = v; } catch (_) {} }
    }
    getAttribute(k) {
      k = String(k).toLowerCase();
      if (k === 'id') return this.id || (k in this._attrs ? '' : null);
      if (k === 'class') return this.className || (k in this._attrs ? '' : null);
      return k in this._attrs ? this._attrs[k] : null;
    }
    hasAttribute(k) { return this.getAttribute(k) !== null; }
    removeAttribute(k) { k = String(k).toLowerCase(); delete this._attrs[k]; if (k === 'id') this.id = ''; if (k === 'class') this.className = ''; }
    get attributes() { return Object.keys(this._attrs).map((name) => ({ name, value: this._attrs[name] })); }
    matches(sel) { return matches(this, sel); }
    closest(sel) { for (let n = this; n && n.nodeType === 1; n = n.parentNode) if (matches(n, sel)) return n; return null; }
    querySelector(sel) { let r = null; walk(this, (n) => (matches(n, sel) ? (r = n, true) : false)); return r; }
    querySelectorAll(sel) { const r = []; walk(this, (n) => { if (matches(n, sel)) r.push(n); }); return listOf(r); }
    getElementsByTagName(tag) { const T = String(tag).toUpperCase(), r = []; walk(this, (n) => { if (n.nodeType === 1 && (T === '*' || n.tagName === T)) r.push(n); }); return listOf(r); }
    getElementsByClassName(c) { const cs = String(c).split(/\s+/).filter(Boolean), r = []; walk(this, (n) => { if (n.nodeType === 1 && cs.every((k) => n.classList.contains(k))) r.push(n); }); return listOf(r); }
    // innerHTML: kept as text children (tags stripped); MV/MZ use it for their error screen and
    // loading messages, which are logged (see ErrorPrinter below)
    get innerHTML() { return this.childNodes.map((c) => (c.nodeType === 3 ? escapeHtml(c.data) : c.outerHTML || '')).join(''); }
    set innerHTML(v) {
      this.childNodes.length = 0;
      const text = unescapeHtml(String(v).replace(/<br\s*\/?>/gi, '\n').replace(/<[^>]*>/g, ''));
      if (text) this.appendChild(new Text(text));
      if (/^error-?printer$/i.test(this.id) && text.trim()) H.log('[game error screen] ' + text.trim().replace(/\n+/g, ' | '));
    }
    get outerHTML() { const t = this.localName; return '<' + t + (this.id ? ' id="' + this.id + '"' : '') + '>' + this.innerHTML + '</' + t + '>'; }
    get innerText() { return this.textContent; } set innerText(v) { this.textContent = v; }
    insertAdjacentHTML(pos, html) { const d = new Element('div'); d.innerHTML = html; for (const c of d.childNodes.slice()) this.appendChild(c); }
    append(...ns) { for (const n of ns) this.appendChild(typeof n === 'string' ? new Text(n) : n); }
    prepend(...ns) { for (const n of ns.reverse()) this.insertBefore(typeof n === 'string' ? new Text(n) : n, this.firstChild); }
    // layout: everything sits at 0,0 with its own size (canvases) or the window's
    getBoundingClientRect() {
      const w = this.offsetWidth, h = this.offsetHeight;
      return { left: 0, top: 0, x: 0, y: 0, width: w, height: h, right: w, bottom: h };
    }
    getClientRects() { return [this.getBoundingClientRect()]; }
    get offsetLeft() { return 0; } get offsetTop() { return 0; } get offsetParent() { return this.parentElement; }
    get offsetWidth() { return parseFloat(this.style.width) || this.width || 0; }
    get offsetHeight() { return parseFloat(this.style.height) || this.height || 0; }
    get clientWidth() { return this.offsetWidth; } get clientHeight() { return this.offsetHeight; }
    get scrollWidth() { return this.offsetWidth; } get scrollHeight() { return this.offsetHeight; }
    focus() { if (G.document) G.document.activeElement = this; }
    blur() { if (G.document && G.document.activeElement === this) G.document.activeElement = G.document.body; }
    click() { I.dispatch(this, new G.MouseEvent('click', { bubbles: true, cancelable: true })); }
    scrollIntoView() {}
    requestFullscreen() { return Promise.resolve(); }
    webkitRequestFullScreen() {} mozRequestFullScreen() {} msRequestFullscreen() {}
    requestPointerLock() {}
    animate() { return { finished: Promise.resolve(), cancel() {}, onfinish: null }; }
  }
  G.Element = Element;
  class HTMLElement extends Element {}
  G.HTMLElement = HTMLElement;

  // element classes by tag; others are plain HTMLElements
  const TAGS = Object.create(null);
  I.TAGS = TAGS;
  const defineTag = (name, tag, extra) => {
    const C = extra || class extends HTMLElement { constructor() { super(tag); } };
    Object.defineProperty(C, 'name', { value: name });
    G[name] = C; TAGS[tag] = C;
    return C;
  };
  for (const [n, t] of [['HTMLDivElement', 'div'], ['HTMLSpanElement', 'span'], ['HTMLParagraphElement', 'p'],
    ['HTMLHeadElement', 'head'], ['HTMLHtmlElement', 'html'], ['HTMLBodyElement', 'body'], ['HTMLTitleElement', 'title'],
    ['HTMLMetaElement', 'meta'], ['HTMLBRElement', 'br'], ['HTMLAnchorElement', 'a'], ['HTMLTableElement', 'table'],
    ['HTMLUListElement', 'ul'], ['HTMLLIElement', 'li'], ['HTMLFormElement', 'form'], ['HTMLLabelElement', 'label']]) defineTag(n, t);
  defineTag('HTMLInputElement', 'input', class extends HTMLElement {
    constructor() { super('input'); this.type = 'text'; this.value = ''; this.checked = false; this.disabled = false; this.maxLength = -1; this.placeholder = ''; }
    select() {} setSelectionRange() {}
  });
  defineTag('HTMLTextAreaElement', 'textarea', class extends HTMLElement { constructor() { super('textarea'); this.value = ''; } select() {} });
  defineTag('HTMLButtonElement', 'button', class extends HTMLElement { constructor() { super('button'); this.disabled = false; this.type = 'submit'; } });
  defineTag('HTMLSelectElement', 'select', class extends HTMLElement { constructor() { super('select'); this.value = ''; this.selectedIndex = -1; } get options() { return this.getElementsByTagName('option'); } });
  defineTag('HTMLOptionElement', 'option', class extends HTMLElement { constructor() { super('option'); this.value = ''; this.selected = false; } });
  defineTag('HTMLLinkElement', 'link', class extends HTMLElement { constructor() { super('link'); this.rel = ''; this.href = ''; this.type = ''; } });
  // <style>: @font-face rules are handed to the font loader (fonts in window.js)
  defineTag('HTMLStyleElement', 'style', class extends HTMLElement {
    constructor() {
      super('style'); this.type = 'text/css';
      const el = this;
      this.sheet = { cssRules: [], insertRule(r, i) { this.cssRules.splice(i || 0, 0, { cssText: r }); if (I.onCssText) I.onCssText(r); return i || 0; }, deleteRule(i) { this.cssRules.splice(i, 1); }, get ownerNode() { return el; } };
    }
    get textContent() { return super.textContent; }
    set textContent(v) { super.textContent = v; if (I.onCssText) I.onCssText(String(v)); }
  });

  class HTMLCanvasElement extends HTMLElement {
    constructor() { super('canvas'); this._w = 300; this._h = 150; this._ctx = null; this._kind = null; }
    get width() { return this._w; }
    set width(v) { this._w = (v >>> 0) || 0; if (this._kind === '2d' && this._ctx && this._ctx._resize) this._ctx._resize(); }
    get height() { return this._h; }
    set height(v) { this._h = (v >>> 0) || 0; if (this._kind === '2d' && this._ctx && this._ctx._resize) this._ctx._resize(); }
    getContext(kind, attrs) {
      kind = String(kind);
      const f = I.contextFactories[kind];
      if (!f) { I.logOnce('canvas:' + kind, 'canvas: getContext("' + kind + '") is not supported (null)'); return null; }
      if (this._kind && this._kind !== f.kind) return null;
      if (!this._ctx) { this._ctx = f.create(this, attrs || {}); this._kind = f.kind; }
      return this._ctx;
    }
    toDataURL(type) { I.logOnce('canvas:toDataURL', 'canvas: toDataURL returns an empty image'); return 'data:,'; }
    toBlob(cb) { G.setTimeout(() => cb(new G.Blob([], { type: 'image/png' })), 0); }
    captureStream() { return null; }
  }
  defineTag('HTMLCanvasElement', 'canvas', HTMLCanvasElement);
  I.contextFactories = Object.create(null);   // kind -> {kind, create(canvas, attrs)}

  // ---------------------------------------------------------------- document
  class Document extends Node {
    constructor() {
      super('#document', 9);
      this.documentElement = new TAGS.html(); this.head = new TAGS.head(); this.body = new TAGS.body();
      this.documentElement.appendChild(this.head); this.documentElement.appendChild(this.body);
      this.childNodes.push(this.documentElement); this.documentElement.parentNode = this;
      this.currentScript = null; this.readyState = 'loading'; this.title = '';
      this.visibilityState = 'visible'; this.hidden = false; this.activeElement = this.body;
      this.fullscreenElement = null; this.webkitFullscreenElement = null; this.mozFullScreenElement = null;
      this.fullscreenEnabled = false; this.webkitFullscreenEnabled = false; this.pointerLockElement = null;
      this.cookie = ''; this.referrer = ''; this.characterSet = 'UTF-8'; this.compatMode = 'CSS1Compat'; this.dir = '';
    }
    get defaultView() { return G; }
    get scrollingElement() { return this.documentElement; }
    get URL() { return G.location.href; }
    get documentURI() { return G.location.href; }
    get baseURI() { return G.location.href; }
    createElement(tag) { tag = String(tag).toLowerCase(); const C = TAGS[tag]; const el = C ? new C() : new HTMLElement(tag); el.ownerDocument = this; return el; }
    createElementNS(ns, tag) { return this.createElement(tag); }
    createTextNode(t) { const n = new Text(t); n.ownerDocument = this; return n; }
    createComment(t) { return new Comment(t); }
    createDocumentFragment() { return new DocumentFragment(); }
    createEvent(kind) {
      const e = new G.Event('');
      e.initEvent = (type, bubbles, cancelable) => { e.type = String(type); e.bubbles = !!bubbles; e.cancelable = !!cancelable; };
      e.initCustomEvent = (type, b, c, detail) => { e.initEvent(type, b, c); e.detail = detail; };
      return e;
    }
    getElementById(id) { let r = null; walk(this, (n) => (n.id === String(id) ? (r = n, true) : false)); return r; }
    getElementsByTagName(t) { return Element.prototype.getElementsByTagName.call(this, t); }
    getElementsByClassName(c) { return Element.prototype.getElementsByClassName.call(this, c); }
    getElementsByName(n) { const r = []; walk(this, (x) => { if (x.nodeType === 1 && x.getAttribute('name') === n) r.push(x); }); return listOf(r); }
    querySelector(s) { return Element.prototype.querySelector.call(this, s); }
    querySelectorAll(s) { return Element.prototype.querySelectorAll.call(this, s); }
    hasFocus() { return true; }
    exitFullscreen() { return Promise.resolve(); }
    webkitExitFullscreen() {} webkitCancelFullScreen() {} mozCancelFullScreen() {} msExitFullscreen() {} exitPointerLock() {}
    execCommand() { return false; }
    elementFromPoint() { return this.body; }
    get styleSheets() { return this.getElementsByTagName('style').map((s) => s.sheet); }
    open() {} close() {} write(s) { I.logOnce('document.write', 'document.write ignored'); }
  }
  G.Document = Document; G.HTMLDocument = Document;
  G.document = new Document();
  G.document.head.appendChild(G.document.createElement('title'));
})();
