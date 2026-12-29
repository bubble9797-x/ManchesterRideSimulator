import {readFileSync, writeFileSync, existsSync} from 'node:fs';
import assert from 'node:assert/strict';
import {toLocal} from './geo.mjs';

const file = name => new URL('../../Content/GeoData/'+name,import.meta.url);
const read = path => JSON.parse(readFileSync(path,'utf8'));
// Every track the trams use. A third value on a point means a bridge (height) or a tunnel (null).
const tracks = read(file('tram_lines.json')).routes.map(r=>r.points);
const features = read(process.argv[2]).features;
const cells = new Map(), lanes = new Map(), platforms = [], tramStops = [], skipped = {far:0,raised:0,road:0,tight:0};
function project([lon,lat]) {
  const {east,north}=toLocal(lat,lon);
  return [Math.round(east*100), Math.round(-north*100)];
}
function nearest([x,y],line) {
  let best=Infinity, tangent;
  for(let i=1;i<line.length;i++) {
    const [a,b]=line[i-1], dx=line[i][0]-a, dy=line[i][1]-b;
    const t=Math.max(0,Math.min(1,((x-a)*dx+(y-b)*dy)/(dx*dx+dy*dy)));
    const d=Math.hypot(x-a-t*dx,y-b-t*dy);
    if(d<best) {best=d; tangent=[dx,dy];}
  }
  return {best,tangent};
}
const cell=x=>Math.floor(x/25600);
// Only the pieces of track around a place, so the whole county can be measured closely.
function around(points,reach) {
  const xs=points.map(q=>q[0]), ys=points.map(q=>q[1]);
  const [x0,x1,y0,y1]=[Math.min(...xs)-reach,Math.max(...xs)+reach,Math.min(...ys)-reach,Math.max(...ys)+reach];
  const out=[];
  for(const line of tracks) for(let i=1;i<line.length;i++) {
    const [a,b]=[line[i-1],line[i]];
    if((a[0]===b[0] && a[1]===b[1]) || Math.max(a[0],b[0])<x0 || Math.min(a[0],b[0])>x1 || Math.max(a[1],b[1])<y0 || Math.min(a[1],b[1])>y1) continue;
    out.push([a,b]);
  }
  return out;
}
const inside=([x,y],ring)=>{
  let odd=false;
  for(let i=0,j=ring.length-1;i<ring.length;j=i++) {
    const [a,b]=ring[i],[c,d]=ring[j];
    if((b>y)!==(d>y) && x<(c-a)*(y-b)/(d-b)+a) odd=!odd;
  }
  return odd;
};
/** A street that cars use runs over the platform: the map and the game's road width disagree there. */
function onRoad(ring) {
  const xs=ring.map(q=>cell(q[0])), ys=ring.map(q=>cell(q[1]));
  for(let x=Math.min(...xs);x<=Math.max(...xs);x++) for(let y=Math.min(...ys);y<=Math.max(...ys);y++) {
    const key=x+'_'+y, path=file('cell_'+key+'.json');
    if(!cells.has(key)) cells.set(key,existsSync(path) ? read(path).roads||[] : []);
    for(const r of cells.get(key)) {
      if(r.tunnel || !['major','minor','residential','service'].includes(r.kind)) continue;
      for(let i=1;i<r.pts.length;i++) {
        const [a,b]=[r.pts[i-1],r.pts[i]], n=Math.ceil(Math.hypot(b[0]-a[0],b[1]-a[1])/50)||1;
        for(let j=0;j<=n;j++) if(inside([a[0]+(b[0]-a[0])*j/n,a[1]+(b[1]-a[1])*j/n],ring)) return true;
      }
    }
  }
  return false;
}
for(const {id,geometry:g,properties:p} of features) {
  if(p.type==='tram_platform' && g.type==='Polygon' && g.coordinates.length===1) {
    const ring=g.coordinates[0].slice(0,-1).map(project);
    if(ring.length<3 || ring.length>128) continue;
    const near=around(ring,1000);
    const distance=q=>Math.min(...near.map(line=>nearest(q,line).best));
    if(!ring.some(q=>distance(q)<250)) {skipped.far++; continue;}
    // The slab stands on the ground, so stations on viaducts and in tunnels are left out.
    if(near.some(line=>line.some(q=>q.length>2))) {skipped.raised++; continue;}
    // Pull the boarding edge clear of the 242 cm tram body. Keep outer
    // corners unchanged and sample the resulting edges again below.
    for(const q of ring) {
      const hit=near.map(line=>nearest(q,line)).sort((a,b)=>a.best-b.best)[0];
      if(hit.best>=150) continue;
      const [dx,dy]=hit.tangent, len=Math.hypot(dx,dy);
      const dir=distance([q[0]-dy/len,q[1]+dx/len])>hit.best ? 1 : -1;
      q[0]-=Math.round(dir*dy/len*(150-hit.best));
      q[1]+=Math.round(dir*dx/len*(150-hit.best));
    }
    let clearance=Infinity;
    for(let i=0;i<ring.length;i++) {
      const [x,y]=ring[i], [a,b]=ring[(i+1)%ring.length];
      const n=Math.ceil(Math.hypot(a-x,b-y)/25);
      for(let j=0;j<n;j++) clearance=Math.min(clearance,distance([x+(a-x)*j/n,y+(b-y)*j/n]));
    }
    if(clearance<135) {skipped.tight++; console.log(id,'track clearance cm',Math.round(clearance)); continue;}
    if(onRoad(ring)) {skipped.road++; console.log(id,'has a road over it'); continue;}
    platforms.push({id,ring});
  }
  // Where trams really stop, for make_tram_lines.mjs.
  if(p.type==='tram_stop' && g.type==='Point') tramStops.push(project(g.coordinates));
  if(p.type!=='bus_lane_candidate' || g.type!=='LineString') continue;
  const side=Number(p['busway:right']==='lane')-Number(p['busway:left']==='lane');
  if(!side) continue;
  const line=g.coordinates.map(project), way=Number(id.split('/')[1]);
  const xs=line.map(q=>cell(q[0])), ys=line.map(q=>cell(q[1]));
  for(let x=Math.min(...xs);x<=Math.max(...xs);x++)
    for(let y=Math.min(...ys);y<=Math.max(...ys);y++) {
      const key=x+'_'+y, path=file('cell_'+key+'.json');
      if(!existsSync(path)) continue;
      if(!cells.has(key)) cells.set(key,read(path).roads||[]);
      const pieces=cells.get(key).filter(r=>r.id===way);
      if(!pieces.length || !pieces.every(r=>!r.tunnel && !r.bridge && r.width>=6 &&
         ['major','minor'].includes(r.kind) && r.pts.every(([a,b],i)=>{
           const hit=nearest([a,b],line);
           if(hit.best>75) return false;
           if(!i) return true;
           const [u,v]=r.pts[i-1];
           return (a-u)*hit.tangent[0]+(b-v)*hit.tangent[1]>0;
         }))) continue;
      lanes.set(key+'/'+way,side);
    }
}
// Project the matched cell roads onto the exact directed geometry used by traffic.
// Include the first segment as a guard against stale indices after graph rebuilds.
const segments=new Map();
for(const [key,roads] of cells) for(const road of roads) {
  const side=lanes.get(key+'/'+road.id);
  if(!side) continue;
  for(let i=1;i<road.pts.length;i++) {
    const k=[...road.pts[i-1],...road.pts[i]].map(Math.round).join(',');
    segments.set(k,segments.has(k) && segments.get(k)!==side ? 0 : side);
  }
}
const graph=readFileSync(file('routes.bin'));
assert.equal(graph.toString('ascii',0,4),'MRRT');
const points=16+8*graph.readUInt32LE(8);
const start=points+8*graph.readUInt32LE(points-4)+4;
const segment=i=>[0,4,8,12].map(d=>graph.readInt32LE(points+8*i+d));
const reservations=[];
for(let i=0;i<graph.readUInt32LE(start-4);i++) {
  const at=start+28*i, first=graph.readUInt32LE(at+8), count=graph.readUInt32LE(at+12);
  if(((graph.readUInt32LE(at+24)>>>8)&255)>1) continue;
  const initial=segment(first), side=segments.get(initial.join(','));
  if(!side) continue;
  let match=true;
  for(let j=1;j<count-1;j++) if(segments.get(segment(first+j).join(','))!==side) match=false;
  if(match) reservations.push([i,side,...initial]);
}
assert(reservations.length>0);
console.log(reservations.length,'reserved traffic edges');
const data=JSON.stringify({credit:'© OpenStreetMap contributors, ODbL 1.0',lanes:Object.fromEntries(lanes),platforms,tramStops,reservations})+'\n';
console.log(lanes.size,'lane cell matches',platforms.length,'platforms',tramStops.length,'tram stops, left out',JSON.stringify(skipped));
assert(lanes.size && platforms.length);
if(process.argv.includes('--check')) assert.equal(readFileSync(file('transit.json'),'utf8').trim(),data.trim());
else writeFileSync(file('transit.json'),data);
