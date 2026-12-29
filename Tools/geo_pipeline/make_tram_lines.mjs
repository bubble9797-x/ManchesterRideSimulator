// Tram services over every mapped light rail track in the county, no network access.
// The two central routes (tram_routes.json) are carried on outwards along the same track; the other
// tracks get their own through services. Each point is [x,y], or [x,y,deckZ] on a bridge, or
// [x,y,null] in a tunnel, where the game hides the tram. Stops are the mapped ones that make_transit.mjs
// puts in transit.json. A line without any gets one about every 900 m. The times are the game's own.
import {readFileSync,writeFileSync,readdirSync} from 'node:fs';
import {readFile} from 'node:fs/promises';
import {fileURLToPath} from 'node:url';
import {join} from 'node:path';
import assert from 'node:assert/strict';
const dir=fileURLToPath(new URL('../../Content/GeoData/',import.meta.url));
const pieces=[];
const names=readdirSync(dir).filter(file=>/^cell_-?\d+_-?\d+\.json$/.test(file));
for(let i=0;i<names.length;i+=32) { // the disk is the slow part: 32 at a time, kept in order
  for(const raw of await Promise.all(names.slice(i,i+32).map(file=>readFile(join(dir,file))))) {
    if(!raw.includes('railway:light_rail"') && !raw.includes('railway:tram"')) continue; // most cells: look before decoding
    for(const r of JSON.parse(raw.toString('utf8')).roads) if(/^railway:(light_rail|tram)$/.test(r.kind) && r.pts.length>1) pieces.push(r);
  }
}
const distance=(a,b)=>Math.hypot(a[0]-b[0],a[1]-b[1]);
const key=p=>Math.round(p[0]/100)+','+Math.round(p[1]/100);
const starts=new Map(),ends=new Map();
const put=(map,p,i)=>{const k=key(p);if(!map.has(k))map.set(k,[]);map.get(k).push(i)};
pieces.forEach((p,i)=>{put(starts,p.pts[0],i);put(ends,p.pts.at(-1),i)});
const at=(map,p)=>{ // pieces meeting this point, across rounding
  const found=[],[x,y]=[Math.round(p[0]/100),Math.round(p[1]/100)];
  for(let a=-1;a<=1;a++) for(let b=-1;b<=1;b++) for(const i of map.get((x+a)+','+(y+b))||[]) found.push(i);
  return found;
};
const direction=(a,b)=>{const d=distance(a,b)||1;return [(b[0]-a[0])/d,(b[1]-a[1])/d]};
const used=new Set();
/** The straightest unused piece onwards (or backwards) from a piece; a tram cannot turn sharply. */
function next(i,forward) {
  const p=pieces[i].pts,joint=forward?p.at(-1):p[0];
  const along=forward?direction(p.at(-2),p.at(-1)):direction(p[1],p[0]);
  let best=-1,score=.8;
  for(const j of at(forward?starts:ends,joint)) {
    if(used.has(j) || distance(forward?pieces[j].pts[0]:pieces[j].pts.at(-1),joint)>60) continue;
    const q=pieces[j].pts,way=forward?direction(q[0],q[1]):direction(q.at(-1),q.at(-2));
    const s=along[0]*way[0]+along[1]*way[1];
    if(s>score) {score=s;best=j;}
  }
  return best;
}
function walk(i,forward) {
  const out=[];
  for(let j=next(i,forward);j>=0;j=next(j,forward)) {used.add(j);out.push(j);}
  return forward?out:out.reverse();
}
const line=list=>{
  const points=[];
  for(const i of list) for(const p of pieces[i].pts) {
    const q=[p[0],p[1]];
    if(pieces[i].tunnel) q.push(null); else if(p.length>2) q.push(p[2]);
    if(!points.length || distance(points.at(-1),q)>30) points.push(q);
  }
  return points;
};
const chain=points=>{const c=[0];for(let i=1;i<points.length;i++)c.push(c[i-1]+distance(points[i-1],points[i]));return c};
const nearest=(points,c,stop)=>{
  let best=Infinity,where=0;
  for(let i=1;i<points.length;i++) {
    const [a,b]=[points[i-1],points[i]],l=distance(a,b);
    const t=Math.max(0,Math.min(1,((stop[0]-a[0])*(b[0]-a[0])+(stop[1]-a[1])*(b[1]-a[1]))/(l*l)));
    const d=distance(stop,[a[0]+t*(b[0]-a[0]),a[1]+t*(b[1]-a[1])]);
    if(d<best){best=d;where=c[i-1]+t*l;}
  }
  return [best,where];
};
const mapped=JSON.parse(readFileSync(join(dir,'transit.json'),'utf8')).tramStops;
assert(mapped.length>100,'Run make_transit.mjs first');
const routes=[], met=new Set();
function add(rough,fixed,anchor=0) {
  // Long straights are mapped as two points; the game wants one at least every 200 m.
  const points=[rough[0]];
  for(const q of rough.slice(1)) {
    const p=points.at(-1),n=Math.ceil(distance(p,q)/15000);
    for(let k=1;k<n;k++) points.push(p.slice(0,Math.min(p.length,q.length)).map((v,a)=>v===null||q[a]===null?null:Math.round(v+(q[a]-v)*k/n)));
    points.push(q);
  }
  const c=chain(points),length=c.at(-1);
  if(length<60000) return;
  const keep=fixed.map(s=>Math.round(s)),stops=[...keep];
  // Mapped stops on this very track, clear of each other, the ends and the two fixed ones.
  const found=mapped.map((q,i)=>[...nearest(points,c,q),i]).filter(([d,s])=>d<150 && s>15000 && s<length-15000).sort((a,b)=>a[1]-b[1]);
  for(const [,s,i] of found) {
    met.add(i);
    if(stops.every(k=>Math.abs(k-s)>=15000)) stops.push(Math.round(s));
  }
  // Without any: one about every 900 m, on open ground.
  if(!found.length)
  for(let s=45000;s<length-30000;s+=90000) {
    const i=c.findIndex(v=>v>s);
    if(points[i].length>2 || points[i-1].length>2 || keep.some(k=>Math.abs(k-s)<50000)) continue;
    stops.push(Math.round(s));
  }
  stops.sort((a,b)=>a-b);
  if(!stops.length) return;
  routes.push({anchor:keep.length?keep[anchor]:stops[0],stops,points});
}
// Central routes first, carried on to the end of the track at both ends.
for(const r of JSON.parse(readFileSync(join(dir,'tram_routes.json'),'utf8')).routes) {
  const c=chain(r.points),place=s=>{const i=c.findIndex(v=>v>=s),t=(s-c[i-1])/(c[i]-c[i-1]);return [0,1].map(k=>r.points[i-1][k]+t*(r.points[i][k]-r.points[i-1][k]))};
  const own=pieces.map((p,i)=>i).filter(i=>pieces[i].pts.every(p=>nearest(r.points,c,p)[0]<20));
  own.forEach(i=>used.add(i));
  const first=own.find(i=>distance(pieces[i].pts[0],r.points[0])<30),last=own.find(i=>distance(pieces[i].pts.at(-1),r.points.at(-1))<30);
  assert(first!==undefined && last!==undefined,'Central track not found');
  const points=[...line(walk(first,false)),...r.points,...line(walk(last,true))].filter((p,i,all)=>!i || distance(all[i-1],p)>30);
  const whole=chain(points);
  add(points,[r.centre,r.second].map(s=>{const [d,where]=nearest(points,whole,place(s));assert(d<60);return where}),routes.length?0:1);
}
// Longest remaining tracks first, so a line is not cut short by a siding.
const size=p=>chain(p.pts).at(-1);
for(const i of pieces.map((p,i)=>i).sort((a,b)=>size(pieces[b])-size(pieces[a]))) {
  if(used.has(i)) continue;
  used.add(i);
  add(line([...walk(i,false),i,...walk(i,true)]),[]);
}
let far=0;
for(const r of routes) {
  const c=chain(r.points);
  for(let i=1;i<c.length;i++) assert(c[i]-c[i-1]<20000,'gap in a line');
  far+=c.at(-1);
  console.log(Math.round(c.at(-1)/100),'m',r.stops.length,'stops',r.points.length,'points from',r.points[0].slice(0,2).join(','),'to',r.points.at(-1).slice(0,2).join(','));
}
const all=pieces.reduce((n,p)=>n+size(p),0);
console.log(met.size,'of',mapped.length,'mapped stops are on a line');
console.log(routes.length,'lines cover',Math.round(far/1e5),'of',Math.round(all/1e5),'km of track');
assert(far>all*.8);
const json=JSON.stringify({credit:'\u00a9 OpenStreetMap contributors, ODbL 1.0',routes})+'\n';
const target=join(dir,'tram_lines.json');
if(process.argv.includes('--check')) assert.equal(readFileSync(target,'utf8').trim(),json.trim());
else writeFileSync(target,json);
