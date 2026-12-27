#!/usr/bin/env node
// Builds Content/GeoData/signs.bin: street nameplates and regulatory signs. Run it after
// make_signals.mjs whenever the cells are rebuilt.
//
//   node make_signs.mjs [--output=PATH]
//
// Names, speed limits, one-way streets and give-way points come from OSM. Exact sign positions do
// not: each sign is placed at the junction or limit change that calls for it.
//
// Little-endian, Unreal cm (+X east, +Y south):
//   char[4] 'MRSN', u32 version (1)
//   u32 names, then u16 bytes + UTF-8 per name
//   u32 signs, then i32 x, i32 y (road centre line), f32 dirX, f32 dirY, u8 kind, u8 mph, u16 half road width, i32 name (-1 = none)
// kind: 0 nameplate (dir points away from the junction), 1 give way, 2 speed limit, 3 no entry
// (dir is the way the driver reading the sign is travelling). Bit 7 of kind: one-way road.

import { readdir, readFile, writeFile } from 'node:fs/promises';
import { join, dirname, resolve } from 'node:path';
import { fileURLToPath } from 'node:url';

const DIR = join(dirname(fileURLToPath(import.meta.url)), '..', '..', 'Content', 'GeoData');
const KINDS = new Set(['major', 'minor', 'residential']);
const SNAP = 20; // cm, as make_routes.mjs
const NAMEPLATE = 0, GIVE_WAY = 1, SPEED = 2, NO_ENTRY = 3;

const ways = [], giveWays = [];
const files = (await readdir(DIR)).filter((f) => /^cell_-?\d+_-?\d+\.json$/.test(f));
async function reader() {
  for (let f; (f = files.pop());) {
    const c = JSON.parse(await readFile(join(DIR, f), 'utf8'));
    for (const r of c.roads || []) {
      if (!KINDS.has(r.kind) || r.tunnel || !r.pts || r.pts.length < 2) continue;
      const mph = /^(\d+) mph$/.exec(r.maxspeed || '');
      ways.push({ id: r.id, name: (r.name || '').trim(), pts: r.pts.map((p) => [Math.round(p[0]), Math.round(p[1])]),
        oneway: !!r.oneway, roundabout: !!r.roundabout, bridge: !!r.bridge, mph: mph ? +mph[1] : 0, half: Math.round((r.width || 5.5) * 50) });
    }
    for (const p of c.props || []) if (p.type === 'give_way') giveWays.push({ x: p.p[0], y: p.p[1], dir: p.dir });
  }
}
await Promise.all(Array.from({ length: 24 }, reader));
// File system order must not change the output.
ways.sort((a, b) => a.id - b.id || a.pts[0][0] - b.pts[0][0] || a.pts[0][1] - b.pts[0][1]);
giveWays.sort((a, b) => a.x - b.x || a.y - b.y);

// Every road vertex, with the arms that leave it.
const key = (x, y) => (Math.round(x / SNAP) + 400000) * 1e6 + (Math.round(y / SNAP) + 400000);
const nodes = new Map();
for (const w of ways) w.pts.forEach(([x, y], i) => {
  const k = key(x, y);
  if (!nodes.has(k)) nodes.set(k, { x, y, arms: [] });
  const arms = nodes.get(k).arms;
  if (i > 0) arms.push({ w, i, step: -1 });
  if (i < w.pts.length - 1) arms.push({ w, i, step: 1 });
});
/** Walks up to `want` cm out along an arm, but never past `share` of this piece of road. */
function along(arm, want, share = 0.45) {
  const p = arm.w.pts;
  let room = 0;
  for (let i = arm.i; p[i + arm.step]; i += arm.step) room += Math.hypot(p[i + arm.step][0] - p[i][0], p[i + arm.step][1] - p[i][1]);
  let left = Math.min(want, room * share);
  const travelled = left;
  for (let i = arm.i; p[i + arm.step]; i += arm.step) {
    const dx = p[i + arm.step][0] - p[i][0], dy = p[i + arm.step][1] - p[i][1], len = Math.hypot(dx, dy);
    if (len >= 1 && left <= len) return { x: p[i][0] + dx * left / len, y: p[i][1] + dy * left / len, dx: dx / len, dy: dy / len, travelled };
    left -= len;
  }
  return null;
}

const signs = [];
const recent = new Map(); // 60 m grid, to drop repeats at staggered junctions
function add(kind, p, dx, dy, w, label, apart) {
  const gx = Math.floor(p.x / 6000), gy = Math.floor(p.y / 6000);
  for (let x = gx - 1; x <= gx + 1; x++) for (let y = gy - 1; y <= gy + 1; y++)
    for (const s of recent.get(`${x},${y}`) || [])
      if (s.kind === kind && s.label === label && Math.hypot(s.x - p.x, s.y - p.y) < apart && (kind === NAMEPLATE || s.dx * dx + s.dy * dy > 0.7)) return;
  const s = { kind, x: p.x, y: p.y, dx, dy, half: w.half, oneway: w.oneway, mph: kind === SPEED ? w.mph : 0, name: kind === NAMEPLATE ? w.name : '', label };
  signs.push(s);
  const k = `${gx},${gy}`;
  if (!recent.has(k)) recent.set(k, []);
  recent.get(k).push(s);
}

// Lights replace give-way signs.
const candidate = process.argv.slice(2).find(a=>a.startsWith('--signals='));
const sig = await readFile(candidate ? resolve(candidate.slice(10)) : join(DIR, 'signals.bin'));
if (sig.toString('ascii', 0, 4) !== 'MRSG') throw new Error('unexpected signals.bin');
const lights = new Map();
for (let i = 0, o = 20; i < sig.readUInt32LE(16); i++, o += 32) {
  const x = sig.readInt32LE(o + 16), y = sig.readInt32LE(o + 20), k = `${Math.floor(x / 3000)},${Math.floor(y / 3000)}`;
  if (!lights.has(k)) lights.set(k, []);
  lights.get(k).push([x, y]);
}
function signalled(p) {
  const gx = Math.floor(p.x / 3000), gy = Math.floor(p.y / 3000);
  for (let x = gx - 1; x <= gx + 1; x++) for (let y = gy - 1; y <= gy + 1; y++)
    for (const [lx, ly] of lights.get(`${x},${y}`) || []) if (Math.hypot(lx - p.x, ly - p.y) < 2500) return true;
  return false;
}
/** A give-way line for traffic coming down this arm towards its node. */
function giveWay(arm, back) {
  if (arm.w.bridge || (arm.w.oneway && arm.step > 0)) return;
  const p = along(arm, back, 0.6);
  if (p && !signalled(p)) add(GIVE_WAY, p, -p.dx, -p.dy, arm.w, '', 1500);
}

let unplaced = 0;
for (const g of giveWays) {
  const n = nodes.get(key(g.x, g.y));
  // A tagged point usually sits part-way along a road, just before the junction it belongs to.
  const arms = n ? n.arms.filter((a) => !a.w.roundabout) : [];
  if (!arms.length) { unplaced++; continue; }
  if (n.arms.length > 2) { unplaced++; continue; } // on the junction itself: no way to tell which road gives way
  let toward = null;
  if (g.dir === 'forward' || g.dir === 'backward') toward = g.dir === 'forward' ? 1 : -1;
  else {
    // No direction given: the nearer junction.
    let best = Infinity;
    for (const a of n.arms) {
      let d = 0;
      for (let i = a.i; a.w.pts[i + a.step]; i += a.step) {
        d += Math.hypot(a.w.pts[i + a.step][0] - a.w.pts[i][0], a.w.pts[i + a.step][1] - a.w.pts[i][1]);
        if (nodes.get(key(...a.w.pts[i + a.step])).arms.length > 2) { if (d < best) { best = d; toward = a.step; } break; }
      }
    }
  }
  // Drivers arrive along the arm on the other side of the point.
  const arm = arms.find((a) => a.step === -toward);
  if (!arm) { unplaced++; continue; }
  giveWay(arm, 0);
}

for (const n of nodes.values()) {
  const { arms } = n;
  if (arms.length < 2) continue;
  const junction = arms.length > 2;
  const widest = Math.max(...arms.map((a) => a.w.half));
  // Every roundabout entry gives way.
  if (arms.some((a) => a.w.roundabout)) for (const a of arms) if (!a.w.roundabout) giveWay(a, widest + 100);

  const limits = new Set(arms.map((a) => a.w.mph).filter(Boolean));
  for (const a of arms) {
    if (a.w.bridge || a.w.roundabout) continue;
    const wrongWay = a.w.oneway && a.step < 0;
    if (limits.size > 1 && a.w.mph && !wrongWay) {
      const p = along(a, widest + 1200);
      if (p) add(SPEED, p, p.dx, p.dy, a.w, a.w.mph, 6000);
    }
    // Someone arriving by another road could turn in against the traffic.
    if (junction && wrongWay && arms.some((b) => b !== a && b.w.id !== a.w.id && !(b.w.oneway && b.step > 0))) {
      const p = along(a, widest + 350);
      if (p) add(NO_ENTRY, p, p.dx, p.dy, a.w, '', 1500);
    }
  }
  const names = new Set(arms.map((a) => a.w.name).filter(Boolean));
  if (!junction || names.size < 2) continue;
  for (const name of names) {
    const named = arms.filter((a) => a.w.name === name && !a.w.roundabout && !a.w.bridge);
    // The longest arm has the most room for a plate clear of the corner.
    const spots = named.map((a) => ({ a, p: along(a, widest + 450) })).filter((s) => s.p && s.p.travelled > widest);
    spots.sort((s, t) => t.p.travelled - s.p.travelled);
    if (spots.length) add(NAMEPLATE, spots[0].p, spots[0].p.dx, spots[0].p.dy, spots[0].a.w, name, 5000);
  }
}

const names = [...new Set(signs.map((s) => s.name).filter(Boolean))].sort();
const nameId = new Map(names.map((n, i) => [n, i]));
const text = names.map((n) => Buffer.from(n, 'utf8'));
const buf = Buffer.alloc(16 + text.reduce((a, t) => a + 2 + t.length, 0) + signs.length * 24);
buf.write('MRSN', 0); buf.writeUInt32LE(1, 4); buf.writeUInt32LE(names.length, 8);
let o = 12;
for (const t of text) { buf.writeUInt16LE(t.length, o); t.copy(buf, o + 2); o += 2 + t.length; }
buf.writeUInt32LE(signs.length, o); o += 4;
for (const s of signs) {
  buf.writeInt32LE(Math.round(s.x), o); buf.writeInt32LE(Math.round(s.y), o + 4); buf.writeFloatLE(s.dx, o + 8); buf.writeFloatLE(s.dy, o + 12);
  buf.writeUInt8(s.kind | (s.oneway ? 128 : 0), o + 16); buf.writeUInt8(s.mph, o + 17); buf.writeUInt16LE(s.half, o + 18); buf.writeInt32LE(s.name ? nameId.get(s.name) : -1, o + 20); o += 24;
}
const override = process.argv.slice(2).find((a) => a.startsWith('--output='));
await writeFile(override ? resolve(override.slice(9)) : join(DIR, 'signs.bin'), buf);
const count = (k) => signs.filter((s) => s.kind === k).length;
console.log(JSON.stringify({ nameplates: count(NAMEPLATE), giveWay: count(GIVE_WAY), speed: count(SPEED), noEntry: count(NO_ENTRY),
  names: names.length, giveWayTagged: giveWays.length, giveWayUnplaced: unplaced, bytes: buf.length }));
