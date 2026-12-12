// Table of a run-all.sh folder: per host (mean over the runs) update, render JS and render GL ms
// per frame for each phase, and the ratio of update + render JS to Chromium's (V8 JIT).
//   node tools/bench/summary.mjs <outdir>
import fs from 'node:fs';
import path from 'node:path';
const dir = process.argv[2];
const rows = fs.readFileSync(path.join(dir, 'results.jsonl'), 'utf8').trim().split('\n').map((l) => JSON.parse(l));
const hosts = {};
for (const r of rows) {
  const h = r.run.replace(/-\d+$/, '');
  (hosts[h] = hosts[h] || []).push(r);
}
const avg = (a) => a.reduce((x, y) => x + y, 0) / a.length;
const get = (h, ph, k) => { const ok = hosts[h].filter((r) => r.phases && r.phases[ph]); return ok.length ? avg(ok.map((r) => r.phases[ph][k].mean)) : NaN; };
for (const ph of ['map', 'battle']) {
  console.log(`\n${ph} (ms per frame, mean of ${Object.values(hosts)[0].length} runs)`);
  console.log('host'.padEnd(18) + 'update'.padStart(8) + 'renderJS'.padStart(10) + 'JS sum'.padStart(9) + 'x V8'.padStart(7) + 'renderGL'.padStart(10) + '  checksums');
  const base = get('chromium', ph, 'update') + get('chromium', ph, 'renderJs');
  for (const h of Object.keys(hosts)) {
    const u = get(h, ph, 'update'), j = get(h, ph, 'renderJs'), g = get(h, ph, 'renderGl');
    const cs = [...new Set(hosts[h].map((r) => (r.phases && r.phases[ph] ? r.phases[ph].checksum : r.error)))].join(' | ');
    console.log(h.padEnd(18) + u.toFixed(2).padStart(8) + j.toFixed(2).padStart(10) + (u + j).toFixed(2).padStart(9) +
      ((u + j) / base).toFixed(1).padStart(7) + g.toFixed(2).padStart(10) + '  ' + cs);
  }
}
