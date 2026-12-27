#!/usr/bin/env node
// Builds Content/GeoData/signals.bin: traffic light stop lines and pedestrian crossings placed on
// the road graph in routes.bin. Run it again whenever routes.bin is rebuilt.
//
//   node make_signals.mjs [--output=PATH]
//
// OSM gives signal and crossing positions only. Junction grouping, phases and stop line setbacks
// are inferred here from the road geometry, and timings are fictional (Sim/SignalPlan.h).
//
// Little-endian, Unreal cm (+X east, +Y south):
//   char[4] 'MRSG', u32 version (1), u32 graph points, u32 graph edges (both must match routes.bin)
//   u32 stops,     then i32 edge, f32 s, i32 junction, u32 bits, i32 x, i32 y, f32 dirX, f32 dirY
//                  s = distance from the edge's A end. bits: 0 travels A->B, 1 phase, 2 two-phase junction, 3 one-way road
//   u32 crossings, then i32 edge, f32 s, i32 junction (-1 = zebra), i32 x, i32 y

import { readdir, readFile, writeFile } from 'node:fs/promises';
import { join, dirname, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const DIR = join(dirname(fileURLToPath(import.meta.url)), '..', '..', 'Content', 'GeoData');
const candidate = process.argv.slice(2).find(a=>a.startsWith('--routes='));
const data = await readFile(candidate ? resolve(candidate.slice(9)) : join(DIR, 'routes.bin'));
if (data.toString('ascii', 0, 4) !== 'MRRT' || data.readUInt32LE(4) !== 1) throw new Error('unexpected routes.bin');

let o = 8;
const nN = data.readUInt32LE(o); o += 4 + nN * 8;
const nP = data.readUInt32LE(o); o += 4;
const P = new Int32Array(nP * 2);
for (let i = 0; i < nP * 2; i++, o += 4) P[i] = data.readInt32LE(o);
const nE = data.readUInt32LE(o); o += 4;
const edges = [];
const incident = new Map(); // node -> drivable edges
for (let i = 0; i < nE; i++, o += 28) {
  const flags = data.readUInt32LE(o + 24);
  const e = { id: i, a: data.readUInt32LE(o), b: data.readUInt32LE(o + 4), first: data.readUInt32LE(o + 8), num: data.readUInt32LE(o + 12),
    len: data.readFloatLE(o + 16), oneway: !!(flags & 1), kind: (flags >>> 8) & 255 };
  edges.push(e);
  if (e.kind > 2) continue;
  for (const n of [e.a, e.b]) { if (!incident.has(n)) incident.set(n, []); incident.get(n).push(e); }
}

// 50 m grid of drivable segments.
const G = 5000;
const grid = new Map();
const cellKey = (x, y) => `${x},${y}`;
for (const e of edges) {
  if (e.kind > 2) continue;
  let s = 0;
  for (let i = e.first; i < e.first + e.num - 1; i++) {
    const ax = P[i * 2], ay = P[i * 2 + 1], bx = P[i * 2 + 2], by = P[i * 2 + 3], len = Math.hypot(bx - ax, by - ay);
    const seg = { e, s, ax, ay, bx, by, len };
    for (let x = Math.floor(Math.min(ax, bx) / G); x <= Math.floor(Math.max(ax, bx) / G); x++)
      for (let y = Math.floor(Math.min(ay, by) / G); y <= Math.floor(Math.max(ay, by) / G); y++) {
        const k = cellKey(x, y);
        if (!grid.has(k)) grid.set(k, []);
        grid.get(k).push(seg);
      }
    s += len;
  }
}
function nearest(x, y, max) {
  let best = null;
  for (let gx = Math.floor((x - max) / G); gx <= Math.floor((x + max) / G); gx++)
    for (let gy = Math.floor((y - max) / G); gy <= Math.floor((y + max) / G); gy++)
      for (const seg of grid.get(cellKey(gx, gy)) || []) {
        if (seg.len < 1) continue;
        const t = Math.min(1, Math.max(0, ((x - seg.ax) * (seg.bx - seg.ax) + (y - seg.ay) * (seg.by - seg.ay)) / (seg.len * seg.len)));
        const d = Math.hypot(seg.ax + (seg.bx - seg.ax) * t - x, seg.ay + (seg.by - seg.ay) * t - y);
        if (d <= max && (!best || d < best.d)) best = { d, e: seg.e, s: seg.s + seg.len * t };
      }
  return best;
}
/** Point and A->B direction at distance s along an edge. */
function at(e, s) {
  for (let i = e.first; ; i++) {
    const ax = P[i * 2], ay = P[i * 2 + 1], dx = P[i * 2 + 2] - ax, dy = P[i * 2 + 3] - ay, len = Math.hypot(dx, dy);
    if (len >= 1 && (s <= len || i >= e.first + e.num - 2)) { const t = Math.min(1, s / len); return { x: ax + dx * t, y: ay + dy * t, dx: dx / len, dy: dy / len }; }
    if (i >= e.first + e.num - 2) return { x: ax, y: ay, dx: 1, dy: 0 };
    s -= len;
  }
}

const signals = [], crossings = [];
const files = (await readdir(DIR)).filter((f) => /^cell_-?\d+_-?\d+\.json$/.test(f));
async function reader() {
  for (let f; (f = files.pop());) {
    const text = await readFile(join(DIR, f), 'utf8');
    if (!text.includes('"traffic_signals"') && !text.includes('"crossing"')) continue;
    for (const p of JSON.parse(text).props || []) {
      if (p.type === 'traffic_signals') signals.push({ x: p.p[0], y: p.p[1] });
      else if (p.type === 'crossing') crossings.push({ x: p.p[0], y: p.p[1] });
    }
  }
}
await Promise.all(Array.from({ length: 24 }, reader));
// File system order must not change the output.
const order = (a, b) => a.x - b.x || a.y - b.y;
signals.sort(order); crossings.sort(order);

// Junctions: signals within 30 m of each other, limited to 80 m overall so neighbours stay separate.
const junctions = [];
const placed = signals.map((p) => ({ ...p, hit: nearest(p.x, p.y, 300) })).filter((p) => p.hit);
for (const p of placed) {
  let best = null;
  for (let j = junctions.length - 1; j >= 0; j--) {
    const J = junctions[j];
    if (p.x - J.maxX > 3000) continue;
    const near = Math.min(...J.members.map((m) => Math.hypot(m.x - p.x, m.y - p.y)));
    const span = Math.max(...J.members.map((m) => Math.hypot(m.x - p.x, m.y - p.y)));
    if (near <= 3000 && span <= 8000 && (!best || near < best.near)) best = { J, near };
  }
  if (best) { best.J.members.push(p); best.J.maxX = Math.max(best.J.maxX, p.x); }
  else junctions.push({ members: [p], maxX: p.x });
}

const stops = [];
junctions.forEach((J, id) => {
  const cx = J.members.reduce((a, m) => a + m.x, 0) / J.members.length, cy = J.members.reduce((a, m) => a + m.y, 0) / J.members.length;
  const local = [];
  /** A stop line `back` cm before distance s, for traffic going forward (A->B) or backward. */
  const add = (e, s, forward, back) => {
    if (!forward && e.oneway) return;
    const room = forward ? s : e.len - s;
    back = Math.min(back, room * 0.6);
    const q = forward ? s - back : s + back;
    const p = at(e, q), sign = forward ? 1 : -1;
    local.push({ e, s: q, forward, x: p.x, y: p.y, dx: p.dx * sign, dy: p.dy * sign });
  };
  for (const m of J.members) {
    const { e, s } = m.hit;
    const node = s < 150 ? e.a : e.len - s < 150 ? e.b : -1;
    const around = node < 0 ? [] : incident.get(node);
    if (around.length >= 3) {
      for (const r of around) {
        if (r.b === node) add(r, r.len, true, 900);
        if (r.a === node) add(r, 0, false, 900);
      }
      continue;
    }
    // A stop line on an approach faces the junction. A lone signal (a pedestrian crossing) stops both ways.
    const alone = J.members.length === 1 || Math.hypot(m.x - cx, m.y - cy) < 600;
    const d = at(e, s), toward = d.dx * (cx - m.x) + d.dy * (cy - m.y);
    if (alone || toward > 0) add(e, s, true, alone ? 300 : 0);
    if (alone || toward < 0) add(e, s, false, alone ? 300 : 0);
  }
  // One line per approach: keep the first one drivers reach.
  const kept = local.filter((c) => !local.some((d) => d !== c && d.e === c.e && d.forward === c.forward &&
    (c.forward ? d.s < c.s : d.s > c.s)) ).filter((c, i, list) => list.findIndex((d) => d.e === c.e && d.forward === c.forward) === i);
  if (!kept.length) return;
  const main = kept.reduce((a, b) => (b.e.kind < a.e.kind ? b : a));
  for (const c of kept) c.phase = Math.abs(c.dx * main.dx + c.dy * main.dy) < Math.SQRT1_2 ? 1 : 0;
  const two = kept.some((c) => c.phase);
  for (const c of kept) stops.push({ ...c, junction: id, two });
});

const lines = [];
for (const c of crossings) {
  const hit = nearest(c.x, c.y, 300);
  if (!hit) continue;
  let junction = -1, best = 3000;
  for (const s of stops) {
    const d = Math.hypot(s.x - c.x, s.y - c.y);
    if (d < best) { best = d; junction = s.junction; }
  }
  lines.push({ e: hit.e, s: hit.s, x: c.x, y: c.y, junction });
}

const buf = Buffer.alloc(16 + 4 + stops.length * 32 + 4 + lines.length * 20);
buf.write('MRSG', 0); buf.writeUInt32LE(1, 4); buf.writeUInt32LE(nP, 8); buf.writeUInt32LE(nE, 12);
buf.writeUInt32LE(stops.length, 16); o = 20;
for (const c of stops) {
  buf.writeInt32LE(c.e.id, o); buf.writeFloatLE(c.s, o + 4); buf.writeInt32LE(c.junction, o + 8);
  buf.writeUInt32LE((c.forward ? 1 : 0) | (c.phase << 1) | (c.two ? 4 : 0) | (c.e.oneway ? 8 : 0), o + 12);
  buf.writeInt32LE(Math.round(c.x), o + 16); buf.writeInt32LE(Math.round(c.y), o + 20);
  buf.writeFloatLE(c.dx, o + 24); buf.writeFloatLE(c.dy, o + 28); o += 32;
}
buf.writeUInt32LE(lines.length, o); o += 4;
for (const c of lines) {
  buf.writeInt32LE(c.e.id, o); buf.writeFloatLE(c.s, o + 4); buf.writeInt32LE(c.junction, o + 8);
  buf.writeInt32LE(c.x, o + 12); buf.writeInt32LE(c.y, o + 16); o += 20;
}
const override = process.argv.slice(2).find((a) => a.startsWith('--output='));
await writeFile(override ? resolve(override.slice(9)) : join(DIR, 'signals.bin'), buf);
console.log(JSON.stringify({ signalNodes: signals.length, onRoads: placed.length, junctions: new Set(stops.map((s) => s.junction)).size,
  twoPhase: new Set(stops.filter((s) => s.two).map((s) => s.junction)).size, stops: stops.length,
  crossings: lines.length, controlled: lines.filter((c) => c.junction >= 0).length, bytes: buf.length }));
