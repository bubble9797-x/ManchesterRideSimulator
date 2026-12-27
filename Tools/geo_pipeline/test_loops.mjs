// node test_loops.mjs candidate.bin [graph-before-loop-fix.bin]
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';

function graph(path) {
  const b = readFileSync(path);
  assert.equal(b.toString('ascii',0,4),'MRRT');
  assert.equal(b.readUInt32LE(4),1);
  let pos = 8;
  function block(size) {
    const n = b.readUInt32LE(pos);
    pos += 4;
    const data = b.subarray(pos,pos+n*size);
    pos += n*size;
    assert.equal(data.length,n*size);
    return data;
  }
  const nodes = block(8), points = block(8), edges = block(28);
  assert.equal(b.toString('ascii',pos,pos+4),'MRDZ');
  pos += 4;
  const decks = block(8);
  assert.equal(pos,b.length);
  return {nodes,points,edges,decks};
}
const g = graph(process.argv[2]);
const old = process.argv[3] && graph(process.argv[3]);
if (old) for (const key of Object.keys(g)) {
  assert(g[key].subarray(0,old[key].length).equals(old[key]),'changed original '+key);
}
const square = JSON.parse(readFileSync(new URL('../../Content/GeoData/cell_-32_46.json',import.meta.url)))
  .roads.find(r=>r.id===114878130);
const xy = i=>[g.points.readInt32LE(i*8),g.points.readInt32LE(i*8+4)];
function edge(i) {
  const at = j=>g.edges.readUInt32LE(i*28+j);
  const a=at(0), b=at(4), first=at(8), count=at(12);
  assert(a!==b && a*8<g.nodes.length && b*8<g.nodes.length);
  assert(count>=2 && (first+count)*8<=g.points.length);
  assert(g.edges.readFloatLE(i*28+16)>0);
  return {a,b,first,count,flags:at(24),cost:at(20)};
}
let found=false, loops=0, directed=0;
for(let i=old ? old.edges.length/28 : 0;i<g.edges.length/28;i++) {
  const e=edge(i);
  const match=xy(e.first).every((v,k)=>v===square.pts[0][k]);
  if (!old && !match) continue;
  const f=edge(++i);
  assert.equal(e.b,f.a);
  assert.equal(f.b,e.a);
  assert.equal(e.flags,f.flags);
  assert.equal(e.cost,f.cost);
  assert.deepEqual(xy(e.first+e.count-1),xy(f.first));
  if (match) {
    const shape=r=>Array.from({length:r.count},(_,j)=>xy(r.first+j));
    assert.deepEqual([...shape(e),...shape(f).slice(1)],square.pts);
    found=true;
  }
  loops++;
  directed+=e.flags&1;
}
assert(found,'Bollin Square missing');
console.log('Bollin Square shape verified',old ? {loops,directed} : '');
