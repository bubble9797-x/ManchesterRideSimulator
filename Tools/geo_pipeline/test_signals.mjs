// node test_signals.mjs [signals.bin] [routes.bin]. Checks every stop line and crossing against the graph.
import { readFileSync } from 'node:fs';
import { join, dirname } from 'node:path';
import { fileURLToPath } from 'node:url';
import assert from 'node:assert/strict';
const DIR = join(dirname(fileURLToPath(import.meta.url)), '..', '..', 'Content', 'GeoData');
const data = readFileSync(process.argv[2] || join(DIR, 'signals.bin'));
const graph = readFileSync(process.argv[3] || join(DIR, 'routes.bin'));

let o = 12 + graph.readUInt32LE(8) * 8;
const points = graph.readUInt32LE(o), pointsAt = o + 4;
o = pointsAt + points * 8;
const edges = graph.readUInt32LE(o), edgesAt = o + 4;
const edge = (i) => ({ first: graph.readUInt32LE(edgesAt + i * 28 + 8), num: graph.readUInt32LE(edgesAt + i * 28 + 12),
  len: graph.readFloatLE(edgesAt + i * 28 + 16), flags: graph.readUInt32LE(edgesAt + i * 28 + 24) });
const point = (i) => [graph.readInt32LE(pointsAt + i * 8), graph.readInt32LE(pointsAt + i * 8 + 4)];
/** Independent walk along the edge: position and direction at s. */
function walk(e, s) {
  for (let i = e.first; i < e.first + e.num - 1; i++) {
    const [ax, ay] = point(i), [bx, by] = point(i + 1), len = Math.hypot(bx - ax, by - ay);
    if (s <= len + 0.5 || i === e.first + e.num - 2) return [ax + (bx - ax) * s / len, ay + (by - ay) * s / len, (bx - ax) / len, (by - ay) / len];
    s -= len;
  }
}

assert.equal(data.toString('ascii', 0, 4), 'MRSG');
assert.equal(data.readUInt32LE(4), 1);
assert.equal(data.readUInt32LE(8), points, 'signals.bin belongs to another routes.bin');
assert.equal(data.readUInt32LE(12), edges, 'signals.bin belongs to another routes.bin');
const stops = data.readUInt32LE(16);
o = 20;
const junctions = new Map(), approaches = new Set();
for (let i = 0; i < stops; i++, o += 32) {
  const id = data.readInt32LE(o), s = data.readFloatLE(o + 4), junction = data.readInt32LE(o + 8), bits = data.readUInt32LE(o + 12);
  const e = edge(id);
  assert(id >= 0 && id < edges && s >= 0 && s <= e.len + 1, `stop ${i} off its road`);
  assert(((e.flags >>> 8) & 255) <= 2, `stop ${i} not on a drivable road`);
  assert(!(e.flags & 1) || (bits & 1), `stop ${i} faces the wrong way on a one-way street`);
  assert.equal(!!(bits & 8), !!(e.flags & 1));
  const [x, y, dx, dy] = walk(e, s), sign = bits & 1 ? 1 : -1;
  assert(Math.hypot(x - data.readInt32LE(o + 16), y - data.readInt32LE(o + 20)) < 3, `stop ${i} position`);
  assert(data.readFloatLE(o + 24) * dx * sign + data.readFloatLE(o + 28) * dy * sign > 0.7, `stop ${i} direction`);
  const approach = `${id}/${bits & 1}/${junction}`;
  assert(!approaches.has(approach), `two stop lines on approach ${approach}`);
  approaches.add(approach);
  if (!junctions.has(junction)) junctions.set(junction, []);
  junctions.get(junction).push({ phase: (bits >> 1) & 1, two: !!(bits & 4), dx: data.readFloatLE(o + 24), dy: data.readFloatLE(o + 28) });
}
for (const [id, list] of junctions) {
  const two = list.some((s) => s.phase);
  assert(list.every((s) => s.two === two), `junction ${id} disagrees about its phases`);
  assert(list.some((s) => !s.phase), `junction ${id} has no main phase`);
}
const crossings = data.readUInt32LE(o); o += 4;
let controlled = 0;
for (let i = 0; i < crossings; i++, o += 20) {
  const id = data.readInt32LE(o), s = data.readFloatLE(o + 4), junction = data.readInt32LE(o + 8), e = edge(id);
  assert(s >= 0 && s <= e.len + 1);
  const [x, y] = walk(e, s);
  assert(Math.hypot(x - data.readInt32LE(o + 12), y - data.readInt32LE(o + 16)) < 302, `crossing ${i} off its road`);
  assert(junction === -1 || junctions.has(junction), `crossing ${i} has an unknown junction`);
  if (junction >= 0) controlled++;
}
assert.equal(o, data.length);
assert(stops && crossings && controlled);
console.log(JSON.stringify({ stops, junctions: junctions.size, crossings, controlled }));
