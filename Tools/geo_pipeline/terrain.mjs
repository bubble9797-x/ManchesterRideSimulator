// Reader for Content/GeoData/terrain.bin (format documented in fetch_terrain.mjs) and the raised ground in
// earthworks.bin beside it (raise_bridges.mjs: 'MREW', u32 version 1, u32 count, then i32 i, i32 j, i32 cm).
import { readFileSync, existsSync } from 'node:fs';
import { dirname, join } from 'node:path';

const LATTICE = 800; // cm, FMRTerrain::LatticeCm

/** Returns { heightCm(x, y), groundZ(x, y) } in Unreal cm relative to the origin height, or null if the file is missing. */
export function loadTerrain(path, { earthworks = true } = {}) {
  if (!existsSync(path)) return null;
  const buf = readFileSync(path);
  if (buf.toString('latin1', 0, 4) !== 'MRTR') throw new Error(`${path}: bad magic`);
  const minX = buf.readInt32LE(8), minY = buf.readInt32LE(12), sp = buf.readUInt32LE(16), nx = buf.readUInt32LE(20), ny = buf.readUInt32LE(24);
  const baseM = buf.readFloatLE(28);
  const h = new Int16Array(buf.buffer.slice(buf.byteOffset + 32, buf.byteOffset + 32 + nx * ny * 2));
  const at = (x, y) => h[Math.min(ny - 1, Math.max(0, y)) * nx + Math.min(nx - 1, Math.max(0, x))] * 10; // dm -> cm
  /** Bilinear height (cm) at Unreal X/Y (cm). Same as FMRTerrain::SampleRaw in the game. */
  const heightCm = (x, y) => {
    const gx = (x - minX) / sp, gy = (y - minY) / sp;
    const x0 = Math.floor(gx), y0 = Math.floor(gy), fx = gx - x0, fy = gy - y0;
    return (at(x0, y0) * (1 - fx) + at(x0 + 1, y0) * fx) * (1 - fy) + (at(x0, y0 + 1) * (1 - fx) + at(x0 + 1, y0 + 1) * fx) * fy;
  };
  const added = new Map(), key = (i, j) => (i + 50000) * 100000 + (j + 50000);
  const works = join(dirname(path), 'earthworks.bin');
  if (earthworks && existsSync(works)) {
    const b = readFileSync(works), n = b.readUInt32LE(8);
    if (b.toString('latin1', 0, 4) !== 'MREW' || b.readUInt32LE(4) !== 1 || b.length !== 12 + n * 12) throw new Error(`${works}: damaged`);
    for (let k = 0, o = 12; k < n; k++, o += 12) added.set(key(b.readInt32LE(o), b.readInt32LE(o + 4)), b.readInt32LE(o + 8));
  }
  /** Ground mesh corner. Same as FMRTerrain::LatticeZ. */
  const latticeZ = (i, j) => heightCm(i * LATTICE, j * LATTICE) + (added.size ? added.get(key(i, j)) ?? 0 : 0);
  return {
    baseM, heightCm, latticeZ, earthworks: added.size,
    /** Height of the ground the game builds. Same as FMRTerrain::GroundZ. */
    groundZ(x, y) {
      const i = Math.floor(x / LATTICE), j = Math.floor(y / LATTICE), fx = x / LATTICE - i, fy = y / LATTICE - j;
      const B = latticeZ(i + 1, j), C = latticeZ(i, j + 1);
      if (fx + fy <= 1) { const A = latticeZ(i, j); return A + (B - A) * fx + (C - A) * fy; }
      const D = latticeZ(i + 1, j + 1);
      return D + (C - D) * (1 - fx) + (B - D) * (1 - fy);
    },
  };
}

/** Height of a way that carries its own (deck), at a point whose ground is `ground` where the ground under its middle is `centre`. Same as MRDeckSurface in the game. */
export function deckSurface(deck, centre, ground) {
  const own = Math.min(1, Math.abs(deck - centre) / 40);
  return deck + (ground - centre) * (1 - own);
}
