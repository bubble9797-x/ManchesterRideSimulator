#!/usr/bin/env node
// Builds Content/GeoData/routes.bin: the road network the game uses for map waypoints (sat-nav).
//
//   node make_routes.mjs
//
// Reads every cell_<x>_<y>.json, keeps the ways you can ride a bike or motorbike on, and splits
// them into edges at junctions (points shared by two or more ways, matched to 20 cm so pieces
// clipped at cell borders join up again). Footways and steps are left out.
//
// Binary, little-endian, Unreal cm (+X east, +Y south):
//   char[4] 'MRRT', u32 version (1)
//   u32 nodes,  then i32 x, i32 y per node
//   u32 points, then i32 x, i32 y per shape point (each edge's points, endpoints included)
//   u32 edges,  then per edge: u32 a, u32 b, u32 firstPoint, u32 numPoints, f32 lengthCm,
//                              f32 costFactor, u32 flags (bit 0 one-way a->b, bits 8..15 kind)
// Traffic attributes occupy previously unused bits. Zero means no attribute on older graphs.
// 1 roundabout, 2 bridge, 3..7 lanes, 16..23 width in decimetres, 24..30 posted mph.
// Bit 31: below the street (an underpass or tunnel).
// Optional trailing MRDZ, u32 count, then (u32 point index, f32 deck cm) for ways that carry their own height.
// kind: 0 major, 1 minor, 2 residential, 3 service, 4 cycleway, 5 track, 6 pedestrian, 7 path, 8 motorway

import { readdir, readFile, writeFile } from 'node:fs/promises';
import { join, dirname, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const HERE = dirname(fileURLToPath(import.meta.url));
const DIR = join(HERE, '..', '..', 'Content', 'GeoData');

// Cost per metre relative to a main road: routes stay on streets you can drive down. Tracks,
// pedestrian streets and paths cost so much that they are only used for the last stretch to a
// waypoint that is on one. Motorways are quicker than anything else; the game leaves them out for
// vehicles that are not allowed there. Tunnels the game cannot build have no heights and are left out.
const KINDS = {
  motorway: [8, 0.6], major: [0, 1.0], minor: [1, 1.0], residential: [2, 1.05], service: [3, 1.6],
  cycleway: [4, 1.3], track: [5, 3.0], pedestrian: [6, 5.0], path: [7, 8.0],
};
const SNAP = 20; // cm

const files = (await readdir(DIR)).filter((f) => /^cell_-?\d+_-?\d+\.json$/.test(f));
function trafficFlags(r) {
  const width = Math.min(255, Math.max(0, Math.round(Number(r.width || 0)*10)));
  const lanes = Math.min(31, Math.max(0, Math.trunc(Number(r.lanes || 0))));
  const speed = String(r.maxspeed ?? '').trim().match(/^(\d+)(?:\s*(mph|km\/h))?$/i);
  const mph = speed ? Math.round(Number(speed[1])*(speed[2]?.toLowerCase()==='mph' ? 1 : 0.621371)) : 0;
  return (r.roundabout ? 2 : 0) | (r.bridge ? 4 : 0) | (lanes<<3) |
    (width<<16) | (Math.min(127, mph)<<24) | (r.sunk ? 1<<31 : 0);
}
const ways = []; // { kind, cost, oneway, pts: Int32Array [x0,y0,...] }
let done = 0;
for (const f of files) {
  const c = JSON.parse(await readFile(join(DIR, f), 'utf8'));
  for (const r of c.roads || []) {
    const k = KINDS[r.kind];
    if (!k || !r.pts || r.pts.length < 2 || (r.tunnel && r.pts[0].length < 3)) continue;
    const pts = new Int32Array(r.pts.length * 2);
    r.pts.forEach((p, i) => { pts[i * 2] = Math.round(p[0]); pts[i * 2 + 1] = Math.round(p[1]); });
    // One-way rules apply to roads, not to cycleways or paths.
    const oneway = !!r.oneway && (k[0] <= 3 || k[0] === 8);
    const deck = r.pts.every(p => Number.isFinite(p[2])) ? r.pts.map(p=>p[2]) : null;
    ways.push({ kind: k[0], cost: k[1], oneway, flags:trafficFlags(r), pts, deck });
  }
  if (++done % 2000 === 0) console.log(`read ${done}/${files.length} cells, ${ways.length} ways`);
}

const key = (x, y) => (Math.round(x / SNAP) + 400000) * 1e6 + (Math.round(y / SNAP) + 400000);
// Pass 1: how many way-points sit on each snapped spot. Ends of every way are always nodes.
const uses = new Map();
for (const w of ways) {
  const n = w.pts.length / 2;
  for (let i = 0; i < n; i++) {
    const k = key(w.pts[i * 2], w.pts[i * 2 + 1]);
    uses.set(k, (uses.get(k) || 0) + (i === 0 || i === n - 1 ? 2 : 1));
  }
}
// Pass 2: nodes and edges.
const nodeOf = new Map();
const nodes = [];
const node = (x, y) => {
  const k = key(x, y);
  let id = nodeOf.get(k);
  if (id === undefined) { id = nodes.length / 2; nodeOf.set(k, id); nodes.push(x, y); }
  return id;
};
const points = [];
const edges = [];
const decks = [];
// Append loops last so existing node, edge and deck sample indices remain stable.
const loops = [];
function emitEdge(w, start, i, a, b) {
    let len = 0;
    const first = points.length / 2;
    for (let j = start; j <= i; j++) {
      points.push(w.pts[j * 2], w.pts[j * 2 + 1]);
      if (j > start) len += Math.hypot(w.pts[j * 2] - w.pts[j * 2 - 2], w.pts[j * 2 + 1] - w.pts[j * 2 - 1]);
      if (w.deck) decks.push([first+j-start,w.deck[j]]);
    }
    edges.push([a, b, first, i - start + 1, len, w.cost, ((w.oneway ? 1 : 0) | (w.kind << 8) | w.flags) >>> 0]);
}
for (const w of ways) {
  const n = w.pts.length / 2;
  let start = 0;
  for (let i = 1; i < n; i++) {
    const x = w.pts[i * 2], y = w.pts[i * 2 + 1];
    if (i < n - 1 && (uses.get(key(x, y)) || 0) < 2) continue;
    const a = node(w.pts[start * 2], w.pts[start * 2 + 1]);
    const b = node(x, y);
    if (a !== b) emitEdge(w, start, i, a, b);
    else if (i > start + 1) loops.push({w, start, end:i, a});
    start = i;
  }
}

// Interior vertices were visited only once in pass 1. Use the farthest as a
// second navigation node so traffic can continue without reversing its edge.
for (const {w, start, end, a} of loops) {
  const p = w.pts;
  let split = start, far = 0;
  for (let j = start + 1; j < end; ++j) {
    const d = Math.hypot(p[2*j]-p[2*start], p[2*j+1]-p[2*start+1]);
    if (d > far) { far = d; split = j; }
  }
  const mid = node(p[2*split], p[2*split+1]);
  if (mid === a) continue;
  emitEdge(w, start, split, a, mid);
  emitEdge(w, split, end, mid, a);
}
console.log('Closed road sections', loops.length);
const nN = nodes.length / 2, nP = points.length / 2, nE = edges.length;
const buf = Buffer.alloc(8 + 4 + nN * 8 + 4 + nP * 8 + 4 + nE * 28 + 8 + decks.length * 8);
let o = 0;
buf.write('MRRT', o); o += 4;
buf.writeUInt32LE(1, o); o += 4;
buf.writeUInt32LE(nN, o); o += 4;
for (let i = 0; i < nodes.length; i++) { buf.writeInt32LE(nodes[i], o); o += 4; }
buf.writeUInt32LE(nP, o); o += 4;
for (let i = 0; i < points.length; i++) { buf.writeInt32LE(points[i], o); o += 4; }
buf.writeUInt32LE(nE, o); o += 4;
for (const e of edges) {
  buf.writeUInt32LE(e[0], o); buf.writeUInt32LE(e[1], o + 4); buf.writeUInt32LE(e[2], o + 8); buf.writeUInt32LE(e[3], o + 12);
  buf.writeFloatLE(e[4], o + 16); buf.writeFloatLE(e[5], o + 20); buf.writeUInt32LE(e[6], o + 24);
  o += 28;
}
buf.write('MRDZ',o); o+=4;
buf.writeUInt32LE(decks.length,o); o+=4;
for (const [point,z] of decks) {
  buf.writeUInt32LE(point,o); buf.writeFloatLE(z,o+4); o+=8;
}
console.log('Bridge deck samples',decks.length);
const override = process.argv.slice(2).find(arg => arg.startsWith('--output='));
await writeFile(override ? resolve(override.slice(9)) : join(DIR, 'routes.bin'), buf);
console.log(`routes.bin: ${nN} nodes, ${nE} edges, ${nP} points, ${(buf.length / 1048576).toFixed(1)} MB`);
