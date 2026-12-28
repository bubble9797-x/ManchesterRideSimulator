// Not used any more: raise_bridges.mjs works out railway bridges along with the roads. Kept because the cells
// up to Build 18 were made with it. Do not run it on cells that raise_bridges.mjs has done.
// Gives railway and tram bridges a deck height, as process_osm.mjs does for road bridges.
// Run after process_osm.mjs:  node add_rail_decks.mjs [--check | --dry]
// A viaduct is often many ways and is split at every cell edge, so the pieces are joined first: where a
// bridge meets ordinary track it is at ground level, and in between it runs straight from one to the other.
import {readFileSync,writeFileSync,readdirSync,existsSync} from 'node:fs';
import {fileURLToPath} from 'node:url';
import {join} from 'node:path';
import assert from 'node:assert/strict';
import {loadTerrain} from './terrain.mjs';
const dir=fileURLToPath(new URL('../../Content/GeoData/',import.meta.url));
const terrain=loadTerrain(join(dir,'terrain.bin'));
assert(terrain,'terrain.bin is missing');
assert(!existsSync(join(dir,'earthworks.bin')),'raise_bridges.mjs has done these cells');
const files=new Map(),bridges=[],ordinary=new Set();
const key=p=>Math.round(p[0])+','+Math.round(p[1]);
for(const file of readdirSync(dir)) {
  if(!/^cell_-?\d+_-?\d+\.json$/.test(file)) continue;
  const text=readFileSync(join(dir,file),'utf8');
  if(!text.includes('"kind":"railway:')) continue;
  const data=JSON.parse(text);
  for(const r of data.roads) {
    if(!r.kind.startsWith('railway:') || r.pts.length<2) continue;
    if(r.bridge && !r.tunnel) {bridges.push(r);if(!files.has(file)) files.set(file,{text,data});}
    else {ordinary.add(key(r.pts[0]));ordinary.add(key(r.pts.at(-1)));}
  }
}
const length=pts=>{let n=0;for(let i=1;i<pts.length;i++)n+=Math.hypot(pts[i][0]-pts[i-1][0],pts[i][1]-pts[i-1][1]);return n};
const nodes=new Map(); // joint -> {z, links}
const node=p=>{const k=key(p);if(!nodes.has(k))nodes.set(k,{z:terrain.heightCm(p[0],p[1]),links:[],fixed:ordinary.has(k)});return nodes.get(k)};
for(const r of bridges) {
  const a=node(r.pts[0]),b=node(r.pts.at(-1)),l=Math.max(1,length(r.pts));
  a.links.push([b,1/l]);b.links.push([a,1/l]);
}
let free=[...nodes.values()];
for(const n of free) if(n.links.length<2) n.fixed=true;
free=free.filter(n=>!n.fixed);
// Joints in the air settle on the straight line between their neighbours.
let moved=Infinity;
for(let k=0;k<200000 && moved>.05;k++) {
  moved=0;
  for(const n of free) {
    let sum=0,weight=0;
    for(const [m,w] of n.links) {sum+=m.z*w;weight+=w;}
    const z=sum/weight;moved=Math.max(moved,Math.abs(z-n.z));n.z=z;
  }
}
assert(moved<=.05,'viaduct heights did not settle');
let high=0,top=0,where='';
for(const r of bridges) {
  const a=node(r.pts[0]).z,b=node(r.pts.at(-1)).z,l=Math.max(1,length(r.pts));
  let along=0;
  r.pts=r.pts.map((p,i)=>{
    if(i) along+=Math.hypot(p[0]-r.pts[i-1][0],p[1]-r.pts[i-1][1]);
    const z=Math.round(a+(b-a)*along/l),up=z-terrain.heightCm(p[0],p[1]);
    if(up>250) high++;
    if(up>top) {top=up;where=p[0]+','+p[1]+' '+(r.name||r.kind);}
    return [p[0],p[1],z];
  });
}
console.log(bridges.length,'bridge pieces in',files.size,'cells;',nodes.size-free.length,'ends on the ground,',free.length,'joints in the air');
console.log(high,'points stand over 2.5 m up, highest',Math.round(top)/100,'m at',where);
let changed=0;
for(const [file,{text,data}] of files) {
  const json=JSON.stringify(data)+(text.endsWith('\n')?'\n':'');
  if(json===text) continue;
  changed++;
  if(process.argv.includes('--check')) assert.fail(file+' has no rail decks');
  if(!process.argv.includes('--dry')) writeFileSync(join(dir,file),json);
}
console.log(changed,'cells changed');
