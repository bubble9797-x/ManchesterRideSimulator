// node test_signs.mjs [signs.bin]. Checks every sign against routes.bin, which is built separately.
import { readFileSync } from 'node:fs';
import { join, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
import assert from 'node:assert/strict';

const DIR = join(dirname(fileURLToPath(import.meta.url)), '..', '..', 'Content', 'GeoData');
const r = readFileSync(join(DIR, 'routes.bin'));
let o = 8;
o += 4 + r.readUInt32LE(o) * 8;
const nP = r.readUInt32LE(o), points = o + 4; o = points + nP * 8;
const G = 5000, grid = new Map();
for (let i = 0, n = r.readUInt32LE(o), e = o + 4; i < n; i++, e += 28) {
  const flags = r.readUInt32LE(e + 24);
  if (((flags >>> 8) & 255) > 2) continue;
  const first = r.readUInt32LE(e + 8), num = r.readUInt32LE(e + 12);
  for (let j = first; j < first + num - 1; j++) {
    const ax = r.readInt32LE(points + j * 8), ay = r.readInt32LE(points + j * 8 + 4), bx = r.readInt32LE(points + j * 8 + 8), by = r.readInt32LE(points + j * 8 + 12);
    const len = Math.hypot(bx - ax, by - ay);
    if (len < 1) continue;
    const seg = { ax, ay, dx: (bx - ax) / len, dy: (by - ay) / len, len, oneway: flags & 1, mph: (flags >>> 24) & 127 };
    for (let x = Math.floor(Math.min(ax, bx) / G); x <= Math.floor(Math.max(ax, bx) / G); x++)
      for (let y = Math.floor(Math.min(ay, by) / G); y <= Math.floor(Math.max(ay, by) / G); y++) {
        const k = `${x},${y}`;
        if (!grid.has(k)) grid.set(k, []);
        grid.get(k).push(seg);
      }
  }
}
/** Road segments within 5 cm of a point and in line with a direction. */
function under(x, y, dx, dy) {
  const hits = [];
  for (let gx = Math.floor((x - 5) / G); gx <= Math.floor((x + 5) / G); gx++) for (let gy = Math.floor((y - 5) / G); gy <= Math.floor((y + 5) / G); gy++)
    for (const s of grid.get(`${gx},${gy}`) || []) {
      const t = Math.min(s.len, Math.max(0, (x - s.ax) * s.dx + (y - s.ay) * s.dy));
      if (Math.hypot(s.ax + s.dx * t - x, s.ay + s.dy * t - y) > 5) continue;
      const cos = s.dx * dx + s.dy * dy;
      if (Math.abs(cos) > 0.99) hits.push({ ...s, cos });
    }
  return hits;
}

const b = readFileSync(process.argv[2] || join(DIR, 'signs.bin'));
assert.equal(b.toString('ascii', 0, 4), 'MRSN');
assert.equal(b.readUInt32LE(4), 1);
const names = [];
o = 12;
for (let i = 0; i < b.readUInt32LE(8); i++) { const n = b.readUInt16LE(o); names.push(b.toString('utf8', o + 2, o + 2 + n)); o += 2 + n; }
assert(names.every((n) => n && !n.includes('\ufffd')), 'readable names');
const count = b.readUInt32LE(o); o += 4;
assert.equal(b.length, o + count * 24, 'file length');
const totals = [0, 0, 0, 0], used = new Set(); let offGraph = 0;
for (let i = 0; i < count; i++, o += 24) {
  const x = b.readInt32LE(o), y = b.readInt32LE(o + 4), dx = b.readFloatLE(o + 8), dy = b.readFloatLE(o + 12);
  const bits = b.readUInt8(o + 16), kind = bits & 127, mph = b.readUInt8(o + 17), half = b.readUInt16LE(o + 18), name = b.readInt32LE(o + 20);
  const where = `sign ${i} kind ${kind} at ${x},${y}`;
  assert(kind <= 3, where);
  assert(Math.abs(Math.hypot(dx, dy) - 1) < 1e-3, `${where}: direction`);
  assert(half >= 50 && half < 3000, `${where}: road width ${half}`);
  const roads = under(x, y, dx, dy);
  // make_routes.mjs leaves out roads that loop back to their own junction, so a few signs have nothing to compare with.
  if (!roads.length) { offGraph++; if (kind === 0) used.add(name); continue; }
  assert(roads.some((s) => !!s.oneway === !!(bits & 128)), `${where}: one-way flag`);
  const legal = roads.some((s) => !s.oneway || s.cos > 0);
  if (kind === 0) { assert(names[name], `${where}: name`); used.add(name); } else assert.equal(name, -1, where);
  if (kind === 1 || kind === 2) assert(legal, `${where}: faces traffic that cannot exist`);
  if (kind === 2) assert(roads.some((s) => s.mph === mph), `${where}: limit ${mph}, road ${roads.map((s) => s.mph)}`);
  else assert.equal(mph, 0, where);
  if (kind === 3) assert(roads.some((s) => s.oneway && s.cos < 0), `${where}: road can be entered`);
  totals[kind]++;
}
assert(offGraph <= 20, `${offGraph} signs are not on a road`);
assert.equal(used.size, names.length, 'unused names');
assert(totals.every((t) => t > 100), `too few signs: ${totals}`);
console.log(JSON.stringify({ nameplates: totals[0], giveWay: totals[1], speed: totals[2], noEntry: totals[3], names: names.length, offGraph }));
