#!/usr/bin/env node
// Checks every bridge and underpass in the map after raise_bridges.mjs, with the game's own rule for how
// high a way lies (deckSurface in terrain.mjs, MRDeckSurface in MRGeoWorld.h).
//   node --max-old-space-size=4000 scan_bridges.mjs [folder]
//
//  1. Room: where one street or railway passes over another there is space between them. The ramps of an
//     underground car park wind over each other with less, but never under the 2.1 m of a car park's height bar.
//  2. Steps: ways of one level that share a point have the same height there, and wherever a way with a height
//     of its own ends, another carries on at that height. (A street and the underpass below it can share a point.)
//  3. Dirt park: no earthworks in its cells, whose ground the game shapes itself.
import { readdirSync, readFileSync } from 'node:fs';
import { join, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
import { loadTerrain, deckSurface } from './terrain.mjs';
import { toLatLon } from './geo.mjs';

const DIR = process.argv[2] || join(dirname(fileURLToPath(import.meta.url)), '..', '..', 'Content', 'GeoData');
const T = loadTerrain(join(DIR, 'terrain.bin'));
const where = (x, y) => { const p = toLatLon(x / 100, -y / 100); return `${p.lat.toFixed(5)},${p.lon.toFixed(5)}`; };
const isRail = (r) => r.kind.startsWith('railway');
const big = (r) => isRail(r) || /^(motorway|major|minor|residential|service)$/.test(r.kind);
/** As in raise_bridges.mjs, where the open ends of a tunnel are still part of it. */
const level = (r) => (r.tunnel || (r.sunk && r.layer < 0) ? Math.min(-1, r.layer ?? -1) : r.bridge ? (isRail(r) ? 1.5 : Math.max(1, r.layer || 1)) : 0);
const label = (r) => `${r.name || r.ref || r.kind} (${r.kind} ${r.id}, level ${level(r)})`;
/** What the game draws at a point on the middle of a way: its own height, or the ground. */
const surface = (z, x, y) => { const g = T.groundZ(x, y); return z === undefined ? g : deckSurface(z, g, g); };

let failed = 0;
const check = (ok, text, list = []) => { console.log(`${ok ? 'PASS' : 'FAIL'}  ${text}`); if (!ok) { failed++; for (const l of list.sort((a, b) => a[0] - b[0]).slice(0, 12)) console.log('      ' + l[1]); } };

const files = readdirSync(DIR).filter((f) => /^cell_-?\d+_-?\d+\.json$/.test(f));
let deepest = 0, deepAt = '', open = 0, openAt = '', highest = 0, highAt = '';
let raised = 0, sunk = 0, crossings = 0, parked = 0, least = Infinity;
const tight = [], steps = [], meet = new Map(), looked = new Set();
for (const f of files) {
  // Tunnels without heights are not built. A "passage" goes through a building at street level.
  const roads = JSON.parse(readFileSync(join(DIR, f), 'utf8')).roads.filter((r) => r.pts?.length > 1 && !r.kind.startsWith('waterway') && !(r.tunnel && (isRail(r) || r.pts[0].length < 3)));
  for (const r of roads) if (!isRail(r) && r.kind !== 'steps')
    r.pts.forEach((p, i) => {
      const k = `${p[0]},${p[1]}`, end = i === 0 ? 1 : i === r.pts.length - 1 ? 2 : 0;
      if (!meet.has(k)) meet.set(k, []);
      meet.get(k).push({ z: surface(p[2], p[0], p[1]), r, own: p.length > 2, end: !!end, closed: !!((r.ends || 0) & (end << 2)), level: r.passage ? NaN : level(r) });
    });
  for (const r of roads) {
    if (r.pts[0].length < 3) continue;
    if (r.sunk) sunk++; else raised++;
    if (r.sunk || r.raised) for (const p of r.pts) {
      const h = p[2] - T.groundZ(p[0], p[1]);
      if (!r.tunnel && h < open) { open = h; openAt = `${label(r)} at ${where(p[0], p[1])}`; }
      if (h < deepest) { deepest = h; deepAt = `${label(r)} at ${where(p[0], p[1])}`; }
      if (h > highest) { highest = h; highAt = `${label(r)} at ${where(p[0], p[1])}`; }
    }
    if (!big(r)) continue;
    for (const q of roads) {
      if (q.id === r.id || !big(q) || level(q) === level(r)) continue; // one level: a junction, or a mapping error
      for (let i = 1; i < r.pts.length; i++) for (let j = 1; j < q.pts.length; j++) {
        const a = r.pts[i - 1], b = r.pts[i], u = q.pts[j - 1], v = q.pts[j], d = (b[0] - a[0]) * (v[1] - u[1]) - (b[1] - a[1]) * (v[0] - u[0]);
        if (Math.abs(d) < 1) continue;
        const t = ((u[0] - a[0]) * (v[1] - u[1]) - (u[1] - a[1]) * (v[0] - u[0])) / d, s = ((u[0] - a[0]) * (b[1] - a[1]) - (u[1] - a[1]) * (b[0] - a[0])) / d;
        if (t < 0 || t > 1 || s < 0 || s > 1) continue;
        const x = a[0] + (b[0] - a[0]) * t, y = a[1] + (b[1] - a[1]) * t;
        const atEnd = (w, g, h, m) => (g === 1 && m < .001) || (h === w.pts.length - 1 && m > .999);
        if (atEnd(r, i, i, t) || atEnd(q, j, j, s)) continue; // they join here
        const key = [r.id, q.id].sort().join('_') + '_' + Math.round(x / 200) + '_' + Math.round(y / 200);
        if (looked.has(key)) continue;
        looked.add(key);
        crossings++;
        const gap = Math.abs(surface(a[2] + (b[2] - a[2]) * t, x, y) - surface(q.pts[0].length > 2 ? u[2] + (v[2] - u[2]) * s : undefined, x, y));
        if (r.sunk && q.sunk && r.kind === 'service' && q.kind === 'service' && gap < 440 && gap >= 210) { parked++; continue; }
        least = Math.min(least, gap);
        if (gap < 440) tight.push([gap, `${(gap / 100).toFixed(1)} m  ${label(r)} and ${label(q)} at ${where(x, y)}`]); // 3.6 m under an 80 cm deck
      }
    }
  }
}
let joins = 0, worst = 0;
for (const [k, list] of meet) {
  if (list.length < 2 || !list.some((e) => e.own)) continue;
  joins++;
  let step = 0, a, b;
  const found = (e, o) => { const d = Math.abs(e.z - o.z); if (d > step) { step = d; a = e.r; b = o.r; } };
  for (const e of list) {
    const others = list.filter((o) => o !== e);
    // An underpass is level -1, but a sunk way of level 0 passes below streets of level 0 as well.
    // So can a street on a ramp and the open end of a subway under it, which map layer tells apart.
    const over = (o) => Math.abs(o.z - e.z) > 300 && (o.r.layer || 0) !== (e.r.layer || 0);
    for (const o of others) if (o.level === e.level && !!o.r.sunk === !!e.r.sunk && !over(o)) found(e, o);
    if (e.own && e.end) found(e, others.reduce((m, o) => (Math.abs(o.z - e.z) < Math.abs(m.z - e.z) ? o : m)));
  }
  worst = Math.max(worst, step);
  if (step > 15) { const [x, y] = k.split(',').map(Number); steps.push([-step, `${Math.round(step)} cm  ${label(a)} and ${label(b)} at ${where(x, y)}`]); }
}
check(deepest > -1500 && highest < 2000, /* Marple Bridge crosses an 18 m gorge */ `the deepest underpass is ${(-deepest / 100).toFixed(1)} m down (${deepAt}), the highest approach ${(highest / 100).toFixed(1)} m up (${highAt})`);
check(open > -800, `the deepest open street is ${(-open / 100).toFixed(1)} m down (${openAt})`); // on a hill the way out of an underpass must gain on the hill
console.log(`${raised} raised pieces, ${sunk} sunk pieces, ${T.earthworks} raised ground points`);
check(crossings > 1000 && !tight.length, `${crossings} crossings: ${tight.length} with less than 4.4 m from surface to surface (least ${(least / 100).toFixed(1)} m), and ${parked} car park ramps with 2.1 m or more`, tight);
check(parked <= 6, `${parked} crossings pass as car park ramps`);
check(joins > 1000 && !steps.length, `${joins} joins: ${steps.length} with a step over 15 cm (worst ${Math.round(worst)} cm)`, steps);
{
  const bare = loadTerrain(join(DIR, 'terrain.bin'), { earthworks: false });
  let touched = 0;
  for (const [cx, cy] of [[-120, -11], [84, -30]]) for (let i = 0; i <= 32; i++) for (let j = 0; j <= 32; j++) touched += T.latticeZ(cx * 32 + i, cy * 32 + j) !== bare.latticeZ(cx * 32 + i, cy * 32 + j);
  check(!touched, `dirt park cells: ${touched} ground points moved`);
}
process.exit(failed ? 1 : 0);
