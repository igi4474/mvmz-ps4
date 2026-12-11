// Canvas 2D cases drawn by both Chromium and mvmz (tools/diff/canvas2d.mjs). Each case draws into
// its own canvas; `text` cases get looser limits (glyph rasterisers differ slightly).
// The font under test is "DiffFont" (font.ttf, e.g. a game's M+ font); with a second font
// (font2.ttf, "DiffMain") the family list is "DiffFont, DiffMain", as MZ names its number font
// before its main font, so glyphs missing from the first come from the second.
(() => {
  const F = window.MVMZ_HAS_FONT2 ? 'DiffFont, DiffMain' : 'DiffFont';
  const img = (() => {   // a 64x48 test image made with canvas operations only (same on both sides)
    const c = document.createElement('canvas'); c.width = 64; c.height = 48;
    const x = c.getContext('2d');
    x.fillStyle = '#204080'; x.fillRect(0, 0, 64, 48);
    x.fillStyle = '#e0c040'; x.fillRect(8, 8, 24, 16);
    x.fillStyle = 'rgba(255,40,40,0.5)'; x.fillRect(24, 16, 32, 24);
    x.fillStyle = '#ffffff'; for (let i = 0; i < 64; i += 4) x.fillRect(i, 44, 2, 4);
    return c;
  })();
  const cases = [];
  const add = (name, w, h, draw, kind) => cases.push({ name, w, h, draw, kind: kind || 'shape' });

  // ---------------------------------------------------------------- shapes
  add('fillRect-alpha', 64, 32, (c) => {
    c.fillStyle = '#336699'; c.fillRect(2, 2, 40, 20);
    c.fillStyle = 'rgba(255, 128, 0, 0.5)'; c.fillRect(20, 10, 40, 20);
    c.globalAlpha = 0.25; c.fillStyle = 'lime'; c.fillRect(10, 14, 20, 16);
  });
  add('fillRect-subpixel', 64, 32, (c) => { c.fillStyle = '#000'; c.fillRect(2.5, 2.25, 30.5, 10.6); c.fillRect(40.3, 15.7, 20.2, 12.1); });
  add('clearRect', 64, 32, (c) => { c.fillStyle = 'navy'; c.fillRect(0, 0, 64, 32); c.clearRect(10, 6, 30, 14); });
  add('linear-gradient', 128, 24, (c) => {   // MV gauge
    const g = c.createLinearGradient(4, 0, 124, 0); g.addColorStop(0, '#e08040'); g.addColorStop(1, '#f0c040');
    c.fillStyle = g; c.fillRect(4, 4, 120, 16);
  });
  add('linear-gradient-vertical-3stop', 32, 96, (c) => {
    const g = c.createLinearGradient(0, 0, 0, 96); g.addColorStop(0, 'rgba(0,0,0,0)'); g.addColorStop(0.5, 'rgba(0,0,0,0.6)'); g.addColorStop(1, '#ff0000');
    c.fillStyle = g; c.fillRect(0, 0, 32, 96);
  });
  add('radial-gradient', 64, 64, (c) => {
    const g = c.createRadialGradient(32, 32, 4, 32, 32, 30); g.addColorStop(0, 'white'); g.addColorStop(1, 'rgba(0,0,255,0)');
    c.fillStyle = g; c.fillRect(0, 0, 64, 64);
  });
  add('arc-fill', 64, 64, (c) => { c.fillStyle = '#c03030'; c.beginPath(); c.arc(32, 32, 26, 0, Math.PI * 2); c.fill(); });
  add('arc-stroke', 64, 64, (c) => { c.strokeStyle = '#3030c0'; c.lineWidth = 3; c.beginPath(); c.arc(32, 32, 24, 0.3, Math.PI * 1.6); c.stroke(); });
  add('stroke-joins', 120, 48, (c) => {
    c.lineWidth = 8; c.strokeStyle = '#205020';
    ['miter', 'round', 'bevel'].forEach((j, i) => { c.lineJoin = j; c.beginPath(); c.moveTo(8 + i * 38, 40); c.lineTo(22 + i * 38, 8); c.lineTo(34 + i * 38, 40); c.stroke(); });
  });
  add('stroke-caps', 96, 48, (c) => {
    c.lineWidth = 10; c.strokeStyle = '#804000';
    ['butt', 'round', 'square'].forEach((k, i) => { c.lineCap = k; c.beginPath(); c.moveTo(20 + i * 28, 10); c.lineTo(20 + i * 28, 38); c.stroke(); });
  });
  add('stroke-thin', 64, 32, (c) => { c.strokeStyle = '#000'; c.lineWidth = 1; c.strokeRect(4.5, 4.5, 30, 20); c.beginPath(); c.moveTo(40, 2); c.lineTo(62, 30); c.stroke(); });
  add('bezier', 96, 64, (c) => {
    c.fillStyle = '#7040a0'; c.beginPath(); c.moveTo(8, 56); c.bezierCurveTo(20, 0, 70, 0, 88, 56); c.quadraticCurveTo(48, 30, 8, 56); c.fill();
  });
  add('evenodd', 64, 64, (c) => {
    c.fillStyle = '#008080'; c.beginPath(); c.rect(4, 4, 56, 56); c.rect(16, 16, 32, 32); c.fill('evenodd');
  });
  add('nonzero-star', 64, 64, (c) => {
    c.fillStyle = '#a06000'; c.beginPath();
    for (let i = 0; i < 5; i++) { const a = -Math.PI / 2 + i * 4 * Math.PI / 5; c[i ? 'lineTo' : 'moveTo'](32 + 28 * Math.cos(a), 34 + 28 * Math.sin(a)); }
    c.closePath(); c.fill();
  });
  add('transform', 64, 64, (c) => { c.translate(32, 32); c.rotate(0.5); c.scale(1.5, 0.75); c.fillStyle = '#404040'; c.fillRect(-15, -15, 30, 30); });
  add('clip-rect', 64, 64, (c) => { c.beginPath(); c.rect(10, 10, 30, 30); c.clip(); c.fillStyle = 'red'; c.fillRect(0, 0, 64, 64); });
  add('save-restore', 64, 32, (c) => { c.fillStyle = 'red'; c.save(); c.fillStyle = 'blue'; c.globalAlpha = 0.5; c.fillRect(0, 0, 32, 32); c.restore(); c.fillRect(32, 0, 32, 32); });
  for (const op of ['source-over', 'source-in', 'source-out', 'source-atop', 'destination-over', 'destination-in', 'destination-out',
    'destination-atop', 'lighter', 'copy', 'xor', 'multiply', 'screen', 'overlay', 'darken', 'lighten', 'difference', 'exclusion',
    'hard-light', 'soft-light', 'color-dodge', 'color-burn', 'hue', 'saturation', 'color', 'luminosity']) {
    add('composite-' + op, 48, 48, (c) => {
      c.fillStyle = 'rgba(0, 96, 255, 0.8)'; c.fillRect(4, 4, 28, 28);
      c.globalCompositeOperation = op;
      c.fillStyle = 'rgba(255, 160, 0, 0.7)'; c.beginPath(); c.arc(30, 30, 15, 0, Math.PI * 2); c.fill();
    });
  }

  // ---------------------------------------------------------------- images
  add('drawImage', 80, 64, (c) => { c.drawImage(img, 8, 8); });
  add('drawImage-alpha', 80, 64, (c) => { c.fillStyle = '#888'; c.fillRect(0, 0, 80, 64); c.globalAlpha = 0.5; c.drawImage(img, 8, 8); });
  add('drawImage-scaled-smooth', 160, 120, (c) => { c.imageSmoothingEnabled = true; c.drawImage(img, 0, 0, 64, 48, 4, 4, 150, 110); });
  add('drawImage-scaled-nearest', 160, 120, (c) => { c.imageSmoothingEnabled = false; c.drawImage(img, 0, 0, 64, 48, 4, 4, 150, 110); });
  add('drawImage-subrect', 64, 64, (c) => { c.drawImage(img, 8, 8, 24, 16, 4, 4, 48, 32); });   // MV Bitmap.blt
  add('drawImage-transformed', 96, 96, (c) => { c.translate(48, 48); c.rotate(0.7); c.drawImage(img, -32, -24); });
  add('pattern', 96, 64, (c) => { c.fillStyle = c.createPattern(img, 'repeat'); c.fillRect(0, 0, 96, 64); });
  add('image-data-roundtrip', 64, 48, (c) => {
    c.drawImage(img, 0, 0);
    const d = c.getImageData(0, 0, 64, 48);
    for (let i = 0; i < d.data.length; i += 4) { d.data[i] = 255 - d.data[i]; }
    c.putImageData(d, 0, 0);
  });
  add('image-data-alpha', 32, 16, (c) => {   // premultiplication round trip of semi-transparent pixels
    const d = c.createImageData(32, 16);
    for (let i = 0; i < d.data.length; i += 4) { d.data[i] = (i / 4) % 256; d.data[i + 1] = 200; d.data[i + 2] = 17; d.data[i + 3] = (i / 4 * 7) % 256; }
    c.putImageData(d, 0, 0);
    const e = c.getImageData(0, 0, 32, 16);
    c.clearRect(0, 0, 32, 16);
    for (let i = 0; i < e.data.length; i += 4) e.data[i + 3] = 255;
    c.putImageData(e, 0, 0);
  });

  // ---------------------------------------------------------------- text
  const MV_OUTLINE = (c, s, x, y, size, opts) => {   // MV/MZ Bitmap.drawText: outline then fill
    c.font = (opts && opts.style ? opts.style + ' ' : '') + size + 'px ' + F;
    c.textBaseline = 'alphabetic';
    c.lineJoin = 'round'; c.strokeStyle = 'rgba(0, 0, 0, 0.6)'; c.lineWidth = (opts && opts.outline) || 4;
    c.strokeText(s, x, y, opts && opts.maxWidth);
    c.fillStyle = (opts && opts.color) || '#ffffff';
    c.fillText(s, x, y, opts && opts.maxWidth);
  };
  const bg = (c, w, h) => { c.fillStyle = '#3a4a6a'; c.fillRect(0, 0, w, h); };
  add('text-28', 360, 40, (c) => { c.font = '28px ' + F; c.fillStyle = '#000'; c.fillText('Hello, world! 0123456789', 4, 30); }, 'text');
  add('text-sizes', 300, 150, (c) => {
    c.fillStyle = '#000'; let y = 0;
    for (const s of [12, 16, 20, 26, 36, 52]) { y += s + 2; c.font = s + 'px ' + F; c.fillText('Agjy Wq', 4, y - 4); }
  }, 'text');
  add('text-mv-outline', 360, 48, (c) => { bg(c, 360, 48); MV_OUTLINE(c, 'Potion  x10  Reid  Lv 30', 6, 34, 28); }, 'text');
  add('text-mz-outline-3', 360, 48, (c) => { bg(c, 360, 48); MV_OUTLINE(c, 'Item  Skill  Equip  Status', 6, 34, 26, { outline: 3 }); }, 'text');
  add('text-bold-italic', 300, 80, (c) => {
    c.fillStyle = '#000';
    c.font = 'bold 24px ' + F; c.fillText('Bold text 123', 4, 28);
    c.font = 'italic 24px ' + F; c.fillText('Italic text 123', 4, 64);
  }, 'text');
  add('text-japanese', 300, 44, (c) => { c.font = '28px ' + F; c.fillStyle = '#000'; c.fillText('こんにちは世界、ポーション', 4, 32); }, 'text');
  add('text-maxwidth', 300, 40, (c) => {   // MV squeezes long text with maxWidth
    c.font = '28px ' + F; c.fillStyle = '#000'; c.fillText('This line is far too long for its box', 4, 30, 200);
    c.strokeStyle = 'red'; c.strokeRect(4.5, 4.5, 200, 32);
  }, 'text');
  // one case per textBaseline / textAlign (the guides are faint, so the solid-pixel box is the text)
  for (const [align, base] of [['left', 'alphabetic'], ['left', 'top'], ['center', 'middle'], ['right', 'bottom'], ['left', 'hanging'], ['left', 'ideographic']]) {
    add('text-' + align + '-' + base, 240, 60, (c) => {
      c.strokeStyle = 'rgba(200, 0, 0, 0.3)'; c.beginPath(); c.moveTo(120.5, 0); c.lineTo(120.5, 60); c.moveTo(0, 30.5); c.lineTo(240, 30.5); c.stroke();
      c.fillStyle = '#000'; c.font = '24px ' + F; c.textAlign = align; c.textBaseline = base;
      c.fillText('Agjy ' + base, 120, 30);
    }, 'text');
  }
  add('text-alpha-color', 300, 44, (c) => { bg(c, 300, 44); c.globalAlpha = 0.6; MV_OUTLINE(c, 'Faded 50% HP', 6, 32, 26, { color: '#ff8080' }); }, 'text');
  add('text-subpixel-x', 300, 80, (c) => {
    c.font = '20px ' + F; c.fillStyle = '#000';
    for (let i = 0; i < 4; i++) c.fillText('Phase ' + i, 4 + i * 0.25 + i * 70, 24 + (i % 2) * 32);
  }, 'text');

  // measureText widths (compared as numbers)
  const MEASURE = [['28px', 'Hello, world!'], ['28px', 'Potion'], ['20px', 'WWWWiiii'], ['26px', 'こんにちは'], ['bold 24px', 'Bold text'],
    ['italic 24px', 'Italic text'], ['12px', 'small 0123456789'], ['52px', 'Big']];
  window.MVMZ_DIFF = { cases, measure: MEASURE.map(([f, s]) => ({ font: f + ' ' + F, text: s })) };
})();
