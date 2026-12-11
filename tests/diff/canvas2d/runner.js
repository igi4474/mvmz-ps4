// Draws every case (cases.js) and collects RGBA + measureText widths. In mvmz the results go to
// results-mvmz.json next to index.html (NW.js fs) and the runtime exits; in Chromium the driver
// reads window.MVMZ_RESULTS.
(() => {
  const b64 = (u8) => { let s = ''; for (let i = 0; i < u8.length; i += 0x8000) s += String.fromCharCode.apply(null, u8.subarray(i, i + 0x8000)); return btoa(s); };
  async function run() {
    const face = new FontFace('DiffFont', 'url(font.ttf)');
    await face.load(); document.fonts.add(face);
    if (window.MVMZ_HAS_FONT2) { const f2 = new FontFace('DiffMain', 'url(font2.ttf)'); await f2.load(); document.fonts.add(f2); }
    const out = { cases: [], measure: [] };
    for (const k of MVMZ_DIFF.cases) {
      const cv = document.createElement('canvas'); cv.width = k.w; cv.height = k.h;
      const c = cv.getContext('2d');
      let error = null;
      try { k.draw(c); } catch (e) { error = String(e && e.message || e); }
      const d = cv.getContext('2d').getImageData(0, 0, k.w, k.h).data;
      out.cases.push({ name: k.name, kind: k.kind, w: k.w, h: k.h, error, rgba: b64(new Uint8Array(d.buffer, d.byteOffset, d.byteLength)) });
    }
    const m = document.createElement('canvas').getContext('2d');
    for (const t of MVMZ_DIFF.measure) { m.font = t.font; out.measure.push({ font: t.font, text: t.text, width: m.measureText(t.text).width }); }
    return out;
  }
  window.MVMZ_RESULTS = new Promise((res) => window.addEventListener('load', () => run().then(res, (e) => res({ error: String(e) }))));
  if (typeof require === 'function' && typeof __mvmzTest === 'object') {
    window.MVMZ_RESULTS.then((r) => {
      const fs = require('fs'), path = require('path');
      fs.writeFileSync(path.join(path.dirname(process.mainModule.filename), 'results-mvmz.json'), JSON.stringify(r));
      __mvmzTest.exit(0);
    });
  }
})();
