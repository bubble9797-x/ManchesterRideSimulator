#!/usr/bin/env node
// Finds blank parts of the shipped map: places with streets, but few or no buildings beside them.
//   node report_coverage.mjs [cells folder]
import { readdir, readFile } from 'node:fs/promises';
import { join, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';

const HERE = dirname(fileURLToPath(import.meta.url));
const DIR = process.argv[2] ?? join(HERE, '..', '..', 'Content', 'GeoData');
const files = (await readdir(DIR)).filter((f) => /^cell_-?\d+_-?\d+\.json$/.test(f));
const SIDE = 25600, STREETS = new Set(['residential', 'minor', 'major']);
const cells = [];
let next = 0;
await Promise.all(Array.from({ length: 32 }, async () => {
  while (next < files.length) {
    const f = files[next++], [, x, y] = f.match(/^cell_(-?\d+)_(-?\d+)/).map(Number);
    const c = JSON.parse(await readFile(join(DIR, f), 'utf8'));
    let street = 0, home = 0;
    for (const r of c.roads) {
      if (!STREETS.has(r.kind) || r.tunnel || r.bridge) continue;
      let len = 0;
      for (let i = 1; i < r.pts.length; i++) len += Math.hypot(r.pts[i][0] - r.pts[i - 1][0], r.pts[i][1] - r.pts[i - 1][1]) / 100;
      street += len;
      if (r.kind === 'residential') home += len;
    }
    let built = 0;
    for (const b of c.buildings) built += b.areaM2 || 0;
    cells.push({ x, y, street, home, n: c.buildings.length, built, areas: c.areas.length, lanes: c.roads.filter((r) => r.cycleLane).length });
  }
}));
const km = (x, y) => Math.hypot((x + .5) * SIDE, (y + .5) * SIDE) / 1e5;
const rings = [0, 2, 5, 10, 15, 20, 40];
console.log('distance     cells  streets km  buildings  per street km  home streets, no buildings nearby');
for (let i = 0; i + 1 < rings.length; i++) {
  const g = cells.filter((c) => km(c.x, c.y) >= rings[i] && km(c.x, c.y) < rings[i + 1]);
  const s = g.reduce((a, c) => a + c.street, 0) / 1000, n = g.reduce((a, c) => a + c.n, 0);
  const bare = g.filter((c) => c.home > 300 && c.n < c.home / 60);
  console.log(`${rings[i]}-${rings[i + 1]} km`.padEnd(12), String(g.length).padStart(6), s.toFixed(0).padStart(10), String(n).padStart(10), (n / s).toFixed(1).padStart(13), String(bare.length).padStart(8));
}
const bare = cells.filter((c) => c.home > 300 && c.n < c.home / 60).sort((a, b) => b.home - a.home);
console.log(`cells with homes missing: ${bare.length} of ${cells.filter((c) => c.home > 300).length} with home streets`);
console.log(`cells with nothing at all: ${cells.filter((c) => !c.street && !c.n && !c.areas).length}`);
console.log('worst:', bare.slice(0, 12).map((c) => `${c.x}_${c.y} (${c.home.toFixed(0)} m, ${c.n})`).join('  '));
