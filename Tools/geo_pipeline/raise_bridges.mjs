#!/usr/bin/env node
// Gives every bridge room for what passes under it, and takes underpasses below the street.
//
//   node --max-old-space-size=8000 raise_bridges.mjs [--dry] [--in=folder] [--out=folder]
//
// Run once on cells fresh from process_osm.mjs (it works out railway bridges too, so it replaces
// add_rail_decks.mjs), then make_routes, make_signals, make_transit, make_signs and make_tram_lines.
// OpenStreetMap says which way is on top but not how high, so heights are worked out here:
//
//  1. Bridges run straight between the places where they meet ordinary ways.
//  2. Where a bridge crosses a street or a railway its deck must be 5.6 m up (6.2 m over tram wires).
//     Every way joined to it climbs to that height at a slope its kind allows, so nothing has a step.
//  3. The ground is raised under the approaches (earthworks.bin, on the game's 8 m ground lattice),
//     but never under a street that stays low. Where the ground cannot follow, the way carries its own
//     height ([x,y,z] points, "raised") and the game builds walls under it.
//  4. A tunnel under a street or railway goes down instead. Its open ramps are "sunk", and "cuts" in
//     each cell are the outlines where the game leaves the ground out. A tunnel that only runs through
//     a building stays at street level and is marked "passage".
//  5. Streets drawn across mapped water get a "bank" area, so they are not painted as water.
import {readFileSync,writeFileSync,readdirSync,existsSync,mkdirSync} from 'node:fs';
import {join,resolve} from 'node:path';
import {fileURLToPath} from 'node:url';
import assert from 'node:assert/strict';
import {loadTerrain} from './terrain.mjs';
import {toLatLon,carriageway} from './geo.mjs';

const option=name=>process.argv.slice(2).find(a=>a.startsWith('--'+name+'='))?.slice(name.length+3);
const GEO=option('in')?resolve(option('in')):fileURLToPath(new URL('../../Content/GeoData/',import.meta.url));
const DRY=process.argv.includes('--dry'),OUT=option('out')?resolve(option('out')):GEO;
const started=Date.now(),say=text=>console.log(((Date.now()-started)/1000).toFixed(0).padStart(4)+' s  '+text);
const place=(x,y)=>{const p=toLatLon(x/100,-y/100);return p.lat.toFixed(5)+','+p.lon.toFixed(5)};
const L=800,CELL=25600;
const T=loadTerrain(join(GEO,'terrain.bin'),{earthworks:false});
assert(T,'terrain.bin is missing');

// ---------------------------------------------------------------- rules
const GRADE={motorway:.04,major:.06,minor:.08,residential:.09,service:.1,track:.12,cycleway:.12,pedestrian:.1,footway:.15,path:.15,steps:.5};
const RANK={motorway:6,major:5,minor:4,residential:3,service:2,track:2,cycleway:1,pedestrian:1,footway:1,path:1,steps:1};
const ROOM=560,ROOM_TRAM=620,ROOM_FOOT=340; // surface to surface, cm (the deck itself is 80 cm)
const CREST=25;    // extra height that rounding the top of the slope may use up
const DECK_GAP=40; // closer to the ground than this, a way simply lies on it

// ---------------------------------------------------------------- read
const cells=new Map(),ways=[],water=[],waterways=[],buildings=[];
for(const f of readdirSync(GEO)) {
  if(!/^cell_-?\d+_-?\d+\.json$/.test(f)) continue;
  const text=readFileSync(join(GEO,f),'utf8'),data=JSON.parse(text);
  cells.set(f,{data,end:text.endsWith('\n')?'\n':'',changed:false});
  data.roads.forEach((r,at)=>{
    assert(!r.raised && !r.sunk,f+' has been through this script already: start from fresh cells');
    if(!r.pts || r.pts.length<2) return;
    if(r.kind.startsWith('waterway')) {if(!r.tunnel && /canal|river/.test(r.kind)) waterways.push(r);return;}
    const rail=r.kind.startsWith('railway');
    if(rail && r.tunnel) return;
    // Cells made before process_osm.mjs knew better have the width of a whole motorway for each carriageway.
    if(r.oneway && ((r.cls==='motorway' && r.width===22) || (r.cls==='trunk' && r.width===14))) {const wide=+carriageway(r.cls,r.lanes||2).toFixed(2);if(wide!==r.width) {r.width=wide;cells.get(f).changed=true;}}
    const light=/light_rail|tram/.test(r.kind);
    ways.push({r,f,at,rail,light,bridge:!!r.bridge && !r.tunnel,tunnel:!!r.tunnel,half:rail?200:(r.width||4)*50,
      // Slip roads climb to the junction they lead to, not the other way round.
      g:rail?(light?.05:.035):/^(motorway|trunk)_link$/.test(r.cls)?.06:(GRADE[r.kind]??.1),rank:rail?5.5:/^(motorway|trunk|primary)_link$/.test(r.cls)?4.2:(RANK[r.kind]??1),
      level:r.tunnel?Math.min(-1,r.layer??-1):r.bridge?(rail?1.5:Math.max(1,r.layer||1)):0,pts:r.pts.map(p=>[p[0],p[1]])});
  });
  for(const a of data.areas) if(a.kind==='water') water.push({ring:a.ring,f});
  for(const b of data.buildings) buildings.push(b.ring);
}
say(ways.length+' ways in '+cells.size+' cells, '+ways.filter(w=>w.bridge).length+' bridge pieces, '+ways.filter(w=>w.tunnel).length+' tunnel pieces');

// ---------------------------------------------------------------- what crosses what
const BUCKET=6400,bucket=(x,y)=>x*100003+y;
const cover=(a,b,m,fn)=>{
  const x0=Math.floor((Math.min(a[0],b[0])-m)/BUCKET),x1=Math.floor((Math.max(a[0],b[0])+m)/BUCKET);
  const y0=Math.floor((Math.min(a[1],b[1])-m)/BUCKET),y1=Math.floor((Math.max(a[1],b[1])+m)/BUCKET);
  for(let y=y0;y<=y1;y++) for(let x=x0;x<=x1;x++) fn(bucket(x,y));
};
const index=(list,pick)=>{
  const grid=new Map();
  list.forEach((w,wi)=>{if(pick(w)) for(let i=1;i<w.pts.length;i++) cover(w.pts[i-1],w.pts[i],0,k=>{let g=grid.get(k);if(!g) grid.set(k,g=[]);g.push([wi,i]);});});
  return grid;
};
const drivable=w=>w.rail || w.rank>=2;
const special=index(ways,w=>w.bridge || w.tunnel),crossings=[],seen=new Set();
let sameLevel=0;
ways.forEach((q,qi)=>{
  for(let j=1;j<q.pts.length;j++) {
    const u=q.pts[j-1],v=q.pts[j];
    cover(u,v,0,k=>{
      for(const [wi,i] of special.get(k)||[]) {
        const w=ways[wi];
        if(wi===qi || (w.r.id===q.r.id && w.rail===q.rail)) continue;
        if((q.bridge || q.tunnel) && wi>qi) continue; // both special: look at the pair once
        const id=wi+'_'+i+'_'+qi+'_'+j;
        if(seen.has(id)) continue;
        const a=w.pts[i-1],b=w.pts[i],d=(b[0]-a[0])*(v[1]-u[1])-(b[1]-a[1])*(v[0]-u[0]);
        if(Math.abs(d)<1) continue;
        const t=((u[0]-a[0])*(v[1]-u[1])-(u[1]-a[1])*(v[0]-u[0]))/d,s=((u[0]-a[0])*(b[1]-a[1])-(u[1]-a[1])*(b[0]-a[0]))/d;
        if(t<0 || t>1 || s<0 || s>1) continue;
        const px=a[0]+(b[0]-a[0])*t,py=a[1]+(b[1]-a[1])*t;
        if([a,b].some(p=>Math.hypot(p[0]-px,p[1]-py)<3 && [u,v].some(o=>o[0]===p[0] && o[1]===p[1]))) continue; // they meet in this point
        seen.add(id);
        if(w.level===q.level) {sameLevel++;continue;}
        const over=w.level>q.level?[wi,i,t]:[qi,j,s],under=w.level>q.level?[qi,j,s]:[wi,i,t];
        if(!ways[under[0]].tunnel && !drivable(ways[under[0]])) continue; // a path under a bridge needs no lift
        const sin=Math.abs(d)/(Math.hypot(b[0]-a[0],b[1]-a[1])*Math.hypot(v[0]-u[0],v[1]-u[1]));
        crossings.push({over,under,sin,x:a[0]+(b[0]-a[0])*t,y:a[1]+(b[1]-a[1])*t,top:[],low:[]});
      }
    });
  }
});
seen.clear();
const bridges=crossings.filter(c=>!ways[c.under[0]].tunnel),dives=crossings.filter(c=>ways[c.under[0]].tunnel);
say(bridges.length+' places to bridge, '+dives.length+' places to pass under, '+sameLevel+' at one level');

// ---------------------------------------------------------------- vertices
// New points go in at every crossing, at both edges of the way there, and every 10 m nearby.
const near=new Set(),cuts=ways.map(()=>null);
for(const c of crossings) cover([c.x,c.y],[c.x,c.y],25000,k=>near.add(k));
const cut=(wi,i,t,list)=>(cuts[wi]??=[]).push([i,t,list]);
function spread(wi,i,t,reach,list) { // the crossing point and both sides of what is there
  const w=ways[wi];
  cut(wi,i,t,list);
  for(const dir of [-1,1]) {
    let left=reach,at=i,s=t;
    for(;;) {
      const p=w.pts[at-1],r=w.pts[at],l=Math.hypot(r[0]-p[0],r[1]-p[1]),room=dir>0?(1-s)*l:s*l;
      if(room>=left) {cut(wi,at,s+dir*left/l,list);break;}
      left-=room;at+=dir;
      if(at<1 || at>=w.pts.length) {cut(wi,at-dir,dir>0?1:0,list);break;}
      s=dir>0?0:1;
    }
  }
}
for(const c of crossings) {
  const [wi,i,t]=c.over,[qi,j,s]=c.under,w=ways[wi],q=ways[qi],sin=Math.max(.35,c.sin);
  if(q.tunnel) {cut(wi,i,t,c.top);spread(qi,j,s,Math.min(2500,(w.half+150)/sin),c.low);}
  else {spread(wi,i,t,Math.min(2500,(q.half+150)/sin),c.top);cut(qi,j,s,c.low);}
}
// Junctions: a point on each road at the edge of the other, where its slope may begin, and one a little further on.
const landing=(half,sin)=>Math.min(1500,half/Math.max(.5,sin)+40);
{
  const at=new Map();
  ways.forEach((w,wi)=>{if(!(w.rail && w.tunnel)) w.pts.forEach((p,k)=>{
    if(!near.has(bucket(Math.floor(p[0]/BUCKET),Math.floor(p[1]/BUCKET)))) return;
    const key=(Math.round(p[0])+2e7)*4e7+(Math.round(p[1])+2e7),l=at.get(key);
    if(l) l.push(wi,k);else at.set(key,[wi,k]);
  });});
  for(const l of at.values()) if(l.length>2) for(let i=0;i<l.length;i+=2) {
    let half=0;
    for(let j=0;j<l.length;j+=2) if(l[j]!==l[i]) half=Math.max(half,ways[l[j]].half);
    if(half<150) continue;
    for(const reach of [landing(half,1),landing(half,.7),landing(half,.5)+100,landing(half,1)+600]) spread(l[i],Math.max(1,l[i+1]),l[i+1]?1:0,reach,null);
  }
}
const X=[],Y=[],shared=new Map();
const vertex=(x,y)=>{const k=(x+2e7)*4e7+(y+2e7);let v=shared.get(k);if(v===undefined){v=X.length;shared.set(k,v);X.push(x);Y.push(y);}return v;};
ways.forEach((w,wi)=>{
  const list=[],orig=[],extra=(cuts[wi]||[]).sort((a,b)=>a[0]-b[0] || a[1]-b[1]);
  let k=0;
  const push=(x,y,own)=>{
    x=Math.round(x);y=Math.round(y);
    const last=list.at(-1);
    if(own) {const v=vertex(x,y);if(v!==last){list.push(v);orig.push(1);}return v;}
    if(last!==undefined && X[last]===x && Y[last]===y) return last;
    X.push(x);Y.push(y);list.push(X.length-1);orig.push(0);return X.length-1; // never shared, even with the way below
  };
  push(w.pts[0][0],w.pts[0][1],true);
  for(let i=1;i<w.pts.length;i++) {
    const a=w.pts[i-1],b=w.pts[i],len=Math.hypot(b[0]-a[0],b[1]-a[1]),at=[];
    let close=false;
    if(len>1000) cover(a,b,0,q=>{close||=near.has(q);});
    if(close) for(let m=1,n=Math.ceil(len/1000);m<n;m++) at.push([m/n,null]);
    while(k<extra.length && extra[k][0]===i) {at.push([extra[k][1],extra[k][2]]);k++;}
    at.sort((p,q)=>p[0]-q[0]);
    const late=[];
    for(const [t,to] of at) {
      if(t*len>len-1) {if(to) late.push(to);continue;}
      const v=push(a[0]+(b[0]-a[0])*t,a[1]+(b[1]-a[1])*t,false);
      if(to) to.push(v);
    }
    const v=push(b[0],b[1],true);
    for(const to of late) to.push(v);
  }
  w.v=list;w.orig=orig;
});
shared.clear();
const N=X.length;
const lattice=new Map(); // raised ground: lattice key -> cm
const latticeKey=(i,j)=>(i+50000)*100000+(j+50000);
const rawAt=(i,j)=>T.heightCm(i*L,j*L);
const triangle=(x,y)=>{ // the ground triangle under a point: [i,j,weight] three times
  const i=Math.floor(x/L),j=Math.floor(y/L),fx=x/L-i,fy=y/L-j;
  return fx+fy<=1?[[i,j,1-fx-fy],[i+1,j,fx],[i,j+1,fy]]:[[i+1,j+1,fx+fy-1],[i,j+1,1-fx],[i+1,j,1-fy]];
};
const ground0=(x,y)=>{let z=0;for(const [i,j,m] of triangle(x,y)) z+=rawAt(i,j)*m;return z;};
const ground1=(x,y)=>{let z=0;for(const [i,j,m] of triangle(x,y)) z+=(lattice.get(latticeKey(i,j))??rawAt(i,j))*m;return z;};

// ---------------------------------------------------------------- the network
const degree=new Uint32Array(N+1);
let links=0;
for(const w of ways) for(let i=1;i<w.v.length;i++) {degree[w.v[i-1]]++;degree[w.v[i]]++;links+=2;}
const first=new Uint32Array(N+1);
for(let i=0;i<N;i++) first[i+1]=first[i]+degree[i];
const fill=first.slice(),to=new Uint32Array(links),fall=new Float32Array(links),dist=new Float32Array(links),of=new Uint32Array(links);
const rank=new Float32Array(N),plain=new Uint8Array(N); // plain: an ordinary way passes here, so a bridge meets the ground
ways.forEach((w,wi)=>{
  for(let i=0;i<w.v.length;i++) {
    const b=w.v[i];
    if(!w.tunnel) rank[b]=Math.max(rank[b],w.rank);
    if(!w.bridge && !w.tunnel) plain[b]=1;
    if(!i) continue;
    const a=w.v[i-1],l=Math.hypot(X[a]-X[b],Y[a]-Y[b]);
    for(const [p,q] of [[a,b],[b,a]]) {to[fill[p]]=q;fall[fill[p]]=l*w.g;dist[fill[p]]=l;of[fill[p]++]=wi;}
  }
});
const G0=new Float32Array(N),Z=new Float32Array(N);
for(let i=0;i<N;i++) G0[i]=Z[i]=ground0(X[i],Y[i]);
{
  // 1. Straight decks. Joints in the air settle between their neighbours.
  const free=[];
  for(let v=0;v<N;v++) {
    if(plain[v] || degree[v]<2) continue;
    const list=[];
    for(let e=first[v];e<first[v+1];e++) if(ways[of[e]].bridge) list.push(to[e],1/Math.max(1,dist[e]));
    if(list.length>2) free.push([v,list]);
  }
  let moved=Infinity,pass=0;
  for(;pass<20000 && moved>.2;pass++) {
    moved=0;
    for(const [v,list] of free) {
      let sum=0,weight=0;
      for(let i=0;i<list.length;i+=2) {sum+=Z[list[i]]*list[i+1];weight+=list[i+1];}
      const z=Z[v]+(sum/weight-Z[v])*1.9;
      moved=Math.max(moved,Math.abs(z-Z[v]));Z[v]=z;
    }
  }
  assert(moved<=.2,'bridge heights did not settle');
  for(const [v] of free) Z[v]=Math.max(Z[v],G0[v]);
}
class Heap {
  constructor() {this.k=[];this.v=[];}
  push(k,v) {const K=this.k,V=this.v;let i=K.length;K.push(k);V.push(v);while(i){const p=(i-1)>>1;if(K[p]<=k)break;K[i]=K[p];V[i]=V[p];i=p;}K[i]=k;V[i]=v;}
  pop() {const K=this.k,V=this.v,r=V[0];this.d=K[0];const k=K.pop(),v=V.pop(),n=K.length;if(n){let i=0;for(;;){let c=2*i+1;if(c>=n)break;if(c+1<n && K[c+1]<K[c])c++;if(K[c]>=k)break;K[i]=K[c];V[i]=V[c];i=c;}K[i]=k;V[i]=v;}return r;}
  get size() {return this.k.length;}
}
const D=new Float64Array(N).fill(Infinity);
let G=G0; // the ground as it is by now
/** How much height a way may win back towards the ground along link e from v: up (sign -1) out of a cutting, or down (sign 1) from a
 *  bridge. On a hillside that is steeper than its kind of way it must gain on the hill, or it would never meet the ground. */
const gain=(e,v,sign,g=1)=>Math.max(fall[e]*g,(G[v]-G[to[e]])*sign+fall[e]*.5);
/** Everything within reach of the sources, D = how far its kind of way may climb or fall on the way there. */
function reach(from,limit,sign,passes) {
  const heap=new Heap(),found=[];
  for(const v of from) if(D[v]>0) {D[v]=0;found.push(v);heap.push(0,v);}
  while(heap.size) {
    const v=heap.pop(),d=heap.d;
    if(d>D[v]) continue;
    for(let e=first[v];e<first[v+1];e++) {
      const u=to[e],n=d+gain(e,v,sign);
      if(n>=limit || n>=D[u] || !passes(ways[of[e]],v)) continue;
      if(D[u]===Infinity) found.push(u);
      D[u]=n;heap.push(n,u);
    }
  }
  return found;
}
const roomFor=w=>w.light?ROOM_TRAM:ROOM;

// ---------------------------------------------------------------- ways that overlap
// Side by side, or where they fork, ways are drawn into each other. Up to SPAN apart in height they are one surface,
// which must have one height; with more between them one passes over the other.
const SPAN=250,FINE=1600,fine=(x,y)=>(x+50000)*100000+y+50000,beside=new Map();
ways.forEach((w,wi)=>{
  if(w.tunnel && w.rail) return;
  for(let k=1;k<w.v.length;k++) {
    const a=w.v[k-1],b=w.v[k];
    if(!near.has(bucket(Math.floor((X[a]+X[b])/2/BUCKET),Math.floor((Y[a]+Y[b])/2/BUCKET)))) continue;
    const m=w.half+60;
    for(let y=Math.floor((Math.min(Y[a],Y[b])-m)/FINE);y<=Math.floor((Math.max(Y[a],Y[b])+m)/FINE);y++) for(let x=Math.floor((Math.min(X[a],X[b])-m)/FINE);x<=Math.floor((Math.max(X[a],X[b])+m)/FINE);x++) {const key=fine(x,y);let l=beside.get(key);if(!l) beside.set(key,l=[]);l.push(wi,k);}
  }
});
/** Calls fn(w, k, t, q, j, u, distance) wherever way w, 250 cm on from the last place, overlaps way q. */
function overlaps(active,takes,extra,fn) {
  for(const w of ways) {
    if(!takes(w)) continue;
    for(let k=1;k<w.v.length;k++) {
      const a=w.v[k-1],b=w.v[k];
      if(!active(a) && !active(b)) continue;
      const n=Math.max(1,Math.ceil(Math.hypot(X[b]-X[a],Y[b]-Y[a])/250));
      for(let m=0;m<=n;m++) {
        const t=m/n,x=X[a]+(X[b]-X[a])*t,y=Y[a]+(Y[b]-Y[a])*t,l=beside.get(fine(Math.floor(x/FINE),Math.floor(y/FINE)));
        if(l) for(let i=0;i<l.length;i+=2) {
          const q=ways[l[i]],j=l[i+1];
          if(q===w || !takes(q)) continue;
          const c=q.v[j-1],e=q.v[j],dx=X[e]-X[c],dy=Y[e]-Y[c],ll=dx*dx+dy*dy;
          if(ll<1) continue;
          const u=((x-X[c])*dx+(y-Y[c])*dy)/ll;
          if(u<0 || u>1) continue;
          const d=Math.hypot(X[c]+dx*u-x,Y[c]+dy*u-y);
          if(d<w.half+q.half+extra) fn(w,k,t,q,j,u,d);
        }
      }
    }
  }
}
/** How far way q is below way w here, or 0 where that is only the slope of a junction: a road is level from side to side, so
 *  two that meet at an angle on a hill cannot agree everywhere. Only ways that run the same way are taken for one surface. */
const passing=new Set(); // ways of which one passes over the other are never one surface, however a ramp winds
for(const c of crossings) {const a=ways[c.over[0]].r.id,b=ways[c.under[0]].r.id;passing.add(a+'_'+b).add(b+'_'+a);}
const asked=new Uint8Array(N); // how often a point was moved: ramps that wind over each other could go on for ever
const gapBeside=(w,k,t,q,j,u,d,height)=>{
  if(passing.has(w.r.id+'_'+q.r.id)) return 0;
  const a=w.v[k-1],b=w.v[k],c=q.v[j-1],e=q.v[j],l=Math.hypot(X[b]-X[a],Y[b]-Y[a])||1,m=Math.hypot(X[e]-X[c],Y[e]-Y[c])||1;
  if(Math.abs((X[b]-X[a])*(Y[e]-Y[c])-(Y[b]-Y[a])*(X[e]-X[c]))>.5*l*m) return 0;
  const za=height(a),zb=height(b),zc=height(c),ze=height(e),by=za+(zb-za)*t-zc-(ze-zc)*u,slack=12+d*Math.max(Math.abs(zb-za)/l,Math.abs(ze-zc)/m);
  return Math.abs(by)>SPAN || Math.abs(by)<slack?0:by-Math.sign(by)*slack*.5;
};
const wanted=new Map();
/** Notes the change that brings way q, u of the way along its piece j, to height by. */
const ask=(q,j,u,by,sign,height)=>{
  const s=(1-u)**2+u*u;
  [[q.v[j-1],1-u],[q.v[j],u]].forEach(([v,m])=>{
    const z=height(v)+by*Math.min(1,m/s);
    if(m>.02 && asked[v]<6 && !(wanted.get(v)*sign>=z*sign)) wanted.set(v,z);
  });
};
/** Moves the wanted points and slopes what joins them. sign 1 goes up, -1 down. */
let still=[]; // the points the last round moved, to report if this does not come to rest
function settle(sign,height,set,passes,most) {
  const heap=new Heap();let count=0;
  for(const v of wanted.keys()) asked[v]=Math.min(200,asked[v]+1);
  still=[...wanted].filter(([v,z])=>(z-height(v))*sign>1).map(([v,z])=>[v,Math.round(z-height(v))]);
  for(const [v,want] of wanted) {const z=sign*Math.min(sign*want,sign*(most.get(v)??sign*Infinity));if((z-height(v))*sign>1) {set(v,z);heap.push(-z*sign,v);count++;}}
  wanted.clear();
  while(heap.size) {
    const v=heap.pop(),z=-heap.d*sign;
    if((height(v)-z)*sign>.01) continue;
    for(let e=first[v];e<first[v+1];e++) {
      const u=to[e];
      if(!passes(ways[of[e]],u)) continue;
      const n=sign*Math.min(sign*(z-sign*gain(e,v,sign,1.25)),sign*(most.get(u)??sign*Infinity));
      if((n-height(u))*sign<=1) continue;
      set(u,n);heap.push(-n*sign,u);
    }
  }
  return count;
}
const stillAt=()=>{
  const at=new Map();
  for(const [v,by] of still) {const k=Math.round(X[v]/10000)+'_'+Math.round(Y[v]/10000),o=at.get(k);if(o) {o.n++;o.by=Math.abs(o.by)>Math.abs(by)?o.by:by;} else at.set(k,{n:1,by,p:place(X[v],Y[v])});}
  return at.size?' | still moving: '+[...at.values()].sort((a,b)=>b.n-a.n).slice(0,8).map(o=>o.n+' at '+o.p+' by '+o.by).join('; '):'';
};
const upHeight=v=>Z[v],upSet=(v,z)=>{Z[v]=z;};
/** Lifts whatever lies beside a raised way up to it. What passes under a bridge stays, and so does the ground just before it. */
function liftBeside() {
  const most=new Map();
  for(const c of bridges) if(c.low!==undefined) {for(const v of reach([c.low],400,0,way=>!way.tunnel || way.passage)) {most.set(v,Math.min(most.get(v)??Infinity,Z[c.low]+3*D[v]));D[v]=Infinity;}}
  overlaps(v=>Z[v]-G0[v]>10,w=>!w.tunnel || w.passage,-10,(w,k,t,q,j,u,d)=>{
    const tram=!!w.rail!==!!q.rail; // a tram in the street is level with it; other tracks have nothing to do with the road beside them
    if(tram && (!(w.light || q.light) || Math.min(w.rank,q.rank)<2 || d>w.half+q.half-200)) return;
    const c=q.v[j-1],e=q.v[j],by=gapBeside(w,k,t,q,j,u,d,upHeight);
    if(by<=0) return;
    if(!tram && q.rank>w.rank+.5 && !(w.rank>=2 && Z[c]-G0[c]>25 && Z[e]-G0[e]>25)) return; // a path does not lift a street
    ask(q,j,u,by,1,upHeight);
  });
  return settle(1,upHeight,upSet,(way,u)=>(!way.tunnel || way.passage) && (way.rank>=2 || rank[u]<2),most);
}
const hard=new Map(); // heights that rounding may not reduce

const joinedTo=new Map(); // tunnel way -> group of joined tunnel ways
{
  const parent=ways.map((w,i)=>i),find=i=>{while(parent[i]!==i) i=parent[i]=parent[parent[i]];return i;},at=new Map();
  ways.forEach((w,wi)=>{if(w.tunnel) for(const v of [w.v[0],w.v.at(-1)]) {if(at.has(v)) parent[find(wi)]=find(at.get(v));else at.set(v,wi);}});
  ways.forEach((w,wi)=>{if(w.tunnel) {const g=find(wi);if(!joinedTo.has(g)) joinedTo.set(g,{ways:[],dives:[]});joinedTo.get(g).ways.push(wi);w.group=g;}});
  for(const c of dives) joinedTo.get(ways[c.under[0]].group).dives.push(c);
}
// A tunnel that passes under no street only runs through a building: an ordinary way, for heights.
for(const {ways:list,dives:over} of joinedTo.values()) if(!over.some(c=>drivable(ways[c.over[0]]))) for(const wi of list) ways[wi].passage=true;

// 2. Raise. Lower bridges first; repeat because one bridge may stand on another's approach.
bridges.sort((a,b)=>ways[a.over[0]].level-ways[b.over[0]].level);
for(const c of bridges) {c.top=[...new Set(c.top)];c.low=c.low[0];c.steep=1;}
const lift=()=>{for(let round=0,changed=1;changed;round++) {
  assert(round<30,'bridge heights keep growing');
  changed=0;
  for(const c of bridges) {
    const w=ways[c.over[0]],room=roomFor(ways[c.under[0]]),need=Z[c.low]+room+CREST;
    if(c.top.every(v=>need-Z[v]<2)) continue;
    changed++;
    const found=reach(c.top,4000,1,way=>!way.tunnel || way.passage);
    let steep=D[c.low]<Infinity?(room+CREST)/Math.max(1,D[c.low]):1;
    for(const v of found) if(rank[v]>w.rank && D[v]>0) steep=Math.max(steep,Math.min(w.rank<2?4:1.6,(need-G0[v])/D[v])); // leave bigger streets alone where a steeper path allows it
    c.steep=Math.max(c.steep,Math.min(steep,w.rank<2?5:3.2));
    for(const v of found) {Z[v]=Math.max(Z[v],need-c.steep*D[v]);D[v]=Infinity;}
  }
}};
lift();
{
  const by=[];
  for(let k=0,n=1;n && k<24;k++) {n=liftBeside();by.push(n);if(k<20) lift();}
  say('ways lifted to the one beside them: '+by.join(' ')+stillAt());
}
for(const c of bridges) for(const v of c.top) hard.set(v,Math.max(hard.get(v)??-Infinity,Z[c.low]+roomFor(ways[c.under[0]])));
const round=(touched,limit)=>{ // ease the kinks at the top and foot of each slope
  const next=new Float32Array(touched.length);
  for(let pass=0;pass<10;pass++) {
    touched.forEach((v,k)=>{
      let sum=0,weight=0;
      for(let e=first[v];e<first[v+1];e++) {const m=1/Math.max(200,dist[e]);sum+=Z[to[e]]*m;weight+=m;}
      next[k]=limit(v,weight?Z[v]+(sum/weight-Z[v])*.5:Z[v]);
    });
    touched.forEach((v,k)=>{Z[v]=next[k];});
  }
};
{
  const lifted=[];
  for(let v=0;v<N;v++) if(Z[v]>G0[v]+10 && degree[v]) lifted.push(v);
  round(lifted,(v,z)=>Math.max(z,hard.get(v)??-Infinity,G0[v]));
  asked.fill(3);
  for(let k=0;k<6 && liftBeside();k++);
  say(lifted.length+' points raised');
}

// 3. Earthworks.
const HIGH=new Map(); // lattice key -> wanted height
for(const w of ways) {
  if(w.bridge || w.tunnel) continue;
  const flat=w.half+(w.rail?150:250);
  for(let k=1;k<w.v.length;k++) {
    const a=w.v[k-1],b=w.v[k],up=Math.max(Z[a]-G0[a],Z[b]-G0[b]);
    if(up<15) continue;
    const m=flat+up/.8+L,dx=X[b]-X[a],dy=Y[b]-Y[a],ll=dx*dx+dy*dy||1;
    for(let j=Math.floor((Math.min(Y[a],Y[b])-m)/L);j<=Math.ceil((Math.max(Y[a],Y[b])+m)/L);j++)
      for(let i=Math.floor((Math.min(X[a],X[b])-m)/L);i<=Math.ceil((Math.max(X[a],X[b])+m)/L);i++) {
        const t=Math.max(0,Math.min(1,((i*L-X[a])*dx+(j*L-Y[a])*dy)/ll)),d=Math.hypot(i*L-X[a]-dx*t,j*L-Y[a]-dy*t);
        const z=Z[a]+(Z[b]-Z[a])*t-Math.max(0,d-flat)*.8,key=latticeKey(i,j);
        if(z>rawAt(i,j)+5 && z>(HIGH.get(key)??-Infinity)) HIGH.set(key,z);
      }
  }
}
// Streets, railways and water that stay lower keep the ground they are on.
const hold=(x,y,z,slack)=>{for(const [i,j] of triangle(x,y)) {const key=latticeKey(i,j),h=HIGH.get(key);if(h!==undefined && z<h-slack) HIGH.set(key,Math.max(z,rawAt(i,j)));}};
const below=new Uint8Array(N); // within 30 m of a bridge overhead: here the ground may not rise at all
for(const c of bridges) {
  const w=ways[c.under[0]],at=w.v.indexOf(c.low);
  for(const dir of [-1,1]) for(let k=at,len=0;k>=0 && k<w.v.length && len<3000;k+=dir) {below[w.v[k]]=1;const n=w.v[k+dir];if(n!==undefined) len+=Math.hypot(X[n]-X[w.v[k]],Y[n]-Y[w.v[k]]);}
}
const close=new Set();
for(const key of HIGH.keys()) {const i=Math.floor(key/100000)-50000,j=key%100000-50000;for(let a=-1;a<=1;a++) for(let b=-1;b<=1;b++) close.add(bucket(Math.floor((i+a)*L/BUCKET),Math.floor((j+b)*L/BUCKET)));}
const sweep=(pts,half,z,slack)=>{
  for(let k=1;k<pts.length;k++) {
    const [a,b]=[pts[k-1],pts[k]];
    let any=false;
    cover(a,b,half,q=>{any||=close.has(q);});
    if(!any) continue;
    const len=Math.hypot(b[0]-a[0],b[1]-a[1])||1,n=Math.ceil(len/200),m=Math.ceil(half/200),nx=-(b[1]-a[1])/len,ny=(b[0]-a[0])/len;
    for(let s=0;s<=n;s++) for(let c=-m;c<=m;c++) {
      const x=a[0]+(b[0]-a[0])*s/n+nx*half*c/m,y=a[1]+(b[1]-a[1])*s/n+ny*half*c/m;
      hold(x,y,z(k,s/n,x,y),slack(k));
    }
  }
};
for(const w of ways) if(!w.tunnel && drivable(w)) sweep(w.v.map(v=>[X[v],Y[v]]),w.half+150,(k,t)=>Z[w.v[k-1]]+(Z[w.v[k]]-Z[w.v[k-1]])*t,k=>w.bridge?60:below[w.v[k]] || below[w.v[k-1]]?20:150);
for(const r of waterways) sweep(r.pts,/canal/.test(r.kind)?500:900,(k,t,x,y)=>ground0(x,y),()=>20);
const inside=(ring,x,y)=>{let hit=false;for(let i=0,j=ring.length-1;i<ring.length;j=i++) {const a=ring[i],b=ring[j];if((a[1]>y)!==(b[1]>y) && x<(b[0]-a[0])*(y-a[1])/(b[1]-a[1])+a[0]) hit=!hit;}return hit;};
const box=ring=>{const b=[Infinity,Infinity,-Infinity,-Infinity];for(const p of ring) {b[0]=Math.min(b[0],p[0]);b[1]=Math.min(b[1],p[1]);b[2]=Math.max(b[2],p[0]);b[3]=Math.max(b[3],p[1]);}return b;};
for(const {ring} of water) {
  const b=box(ring);
  for(let j=Math.ceil(b[1]/L);j*L<=b[3];j++) for(let i=Math.ceil(b[0]/L);i*L<=b[2];i++) {
    const key=latticeKey(i,j);
    if(HIGH.has(key) && inside(ring,i*L,j*L)) HIGH.set(key,rawAt(i,j));
  }
}
for(const [key,z] of HIGH) {const i=Math.floor(key/100000)-50000,j=key%100000-50000;if(z>rawAt(i,j)+5) lattice.set(key,Math.round(z));}
const G1=new Float32Array(N);
for(let i=0;i<N;i++) G1[i]=ground1(X[i],Y[i]);
G=G1;
say(lattice.size+' ground points raised');

// 4. Underpasses.
const sunk=new Uint8Array(N),dug=new Set(),footprint=index(buildings.map(ring=>({pts:ring})),()=>true);
const underBuilding=(x,y)=>{
  const list=new Set();
  cover([x,y],[x,y],3200,k=>{for(const [b] of footprint.get(k)||[]) list.add(b);});
  for(const b of list) if(inside(buildings[b],x,y)) return true;
  return false;
};
let deep=0,level=0,shutCount=0;const shut=[];
const FLOOR=new Map(); // vertex -> floor height
for(const {ways:list,dives:over} of joinedTo.values()) {
  const top=Math.max(...list.map(wi=>ways[wi].rank)),room=top>=2?ROOM:ROOM_FOOT;
  const needs=over.filter(c=>drivable(ways[c.over[0]]));
  if(!needs.length) {level+=list.length;continue;}
  const want=new Map();
  for(const c of needs) for(const v of c.low) want.set(v,Math.min(want.get(v)??Infinity,Z[c.top[0]]-room-CREST));
  for(const wi of list) for(const v of ways[wi].v) if(underBuilding(X[v],Y[v])) want.set(v,Math.min(want.get(v)??Infinity,G1[v]-room-100));
  // Only what this tunnel joins may go down with it: never a bridge or a bigger street.
  const passes=(way,v)=>way.tunnel || (!way.bridge && way.rank<=top && (rank[v]<=top || !plain[v]));
  const floor=new Map();
  let ok=true;
  for(const [v,z] of want) {
    const found=reach([v],2500,-1,passes);
    let steep=1;
    for(const u of found) if(rank[u]>top && D[u]>0) steep=Math.max(steep,(G1[u]-z)/D[u]);
    for(const u of found) if(plain[u] && Z[u]-G1[u]>DECK_GAP && D[u]>0) steep=Math.max(steep,(Z[u]-z)/D[u]);
    if(steep*(top>=2?.08:.15)>(top>=2?.22:.6)) ok=false;
    for(const u of found) {floor.set(u,Math.min(floor.get(u)??Infinity,z+steep*D[u]));D[u]=Infinity;}
    if(!ok) break;
  }
  // Ramps that wind over each other, as in an underground car park, have no room at the width of a road here.
  if(needs.some(c=>c.top.some(v=>floor.get(v)<G1[v]-2))) ok=false;
  if(!ok) {shutCount+=list.length;const v=ways[list[0]].v[0];shut.push((ways[list[0]].r.name||ways[list[0]].r.kind)+' '+place(X[v],Y[v]));for(const wi of list) ways[wi].shut=true;continue;}
  deep+=list.length;
  for(const wi of list) dug.add(wi);
  for(const [v,z] of floor) if(z<G1[v]-2 || list.some(wi=>ways[wi].v.includes(v))) FLOOR.set(v,Math.min(FLOOR.get(v)??Infinity,z));
}
for(const [v,z] of FLOOR) {if(z<Math.max(Z[v],G1[v])-2) {sunk[v]=1;Z[v]=z;} else Z[v]=G1[v];}
const onBridge=new Uint8Array(N);
ways.forEach((w,wi)=>{if(w.bridge) for(const v of w.v) onBridge[v]=1;w.dug=dug.has(wi);});
const surfaceOf=v=>sunk[v]?Z[v]:Z[v]-G1[v]>DECK_GAP?Z[v]:G1[v];
const dig=(v,z)=>{Z[v]=z;sunk[v]=z<G1[v]-2?1:0;};
/** Takes whatever lies beside a sunk way down to it, except a bigger street or a bridge. */
function sinkBeside() {
  const open=w=>!w.rail && (!w.tunnel || w.passage || w.dug);
  overlaps(v=>sunk[v],open,60,(w,k,t,q,j,u,d)=>{
    if(q.bridge) return;
    const c=q.v[j-1],e=q.v[j],by=-gapBeside(w,k,t,q,j,u,d,surfaceOf);
    if(by<=0) return;
    if(q.rank>w.rank+.5 && !(sunk[c] && sunk[e])) return;
    ask(q,j,u,-by,-1,surfaceOf);
  });
  for(const v of [...wanted.keys()]) if(onBridge[v] || (!sunk[v] && rank[v]>3)) wanted.delete(v);
  return settle(-1,surfaceOf,dig,(way,u)=>open(way) && !way.bridge && !onBridge[u] && (sunk[u] || rank[u]<=Math.max(2,way.rank)),new Map());
}
/** Where a ramp above another went down as well, in an underground car park: keeps a car's height between them. */
function sinkUnder() {
  for(const c of dives) {
    if(!dug.has(c.under[0]) || !c.top.some(v=>sunk[v]) || (c.sank??=0)>1) continue; // twice: the two may be joined, and would go down for ever
    const z=Math.min(...c.top.map(surfaceOf))-240-CREST;
    let low=false;
    for(const v of c.low) if(Z[v]>z+1) {low=true;wanted.set(v,Math.min(wanted.get(v)??Infinity,z));}
    if(low) c.sank++;
  }
  return settle(-1,surfaceOf,dig,way=>way.dug,new Map());
}
{
  const by=[];
  asked.fill(0);
  for(let k=0,n=1;n && k<24;k++) {n=sinkBeside()+sinkUnder();by.push(n);}
  say('ways taken down to the one beside them: '+by.join(' ')+stillAt());
}
{
  const low=new Map();
  for(let v=0;v<N;v++) if(sunk[v]) low.set(v,Z[v]);
  const keep=new Map();
  for(const c of dives) if(dug.has(c.under[0]) && drivable(ways[c.over[0]])) for(const v of c.low) keep.set(v,low.get(v)+CREST);
  round([...low.keys()],(v,z)=>Math.min(z,keep.get(v)??Infinity,G1[v]));
  asked.fill(3);
  for(let k=0;k<6 && sinkBeside()+sinkUnder();k++);
  for(let k=0;k<20 && sinkUnder();k++); // headroom counts for more
}
say('tunnels: '+deep+' pieces dug, '+level+' at street level, '+shutCount+' left shut'+(shut.length?' ('+shut.slice(0,60).join('; ')+')':''));

// ---------------------------------------------------------------- write the pieces
const S=new Float32Array(N); // final surface
for(let v=0;v<N;v++) S[v]=surfaceOf(v);
// The far end of a ramp, rounded off, may lie a few cm under the street. That is no ramp: it lies on the ground.
{
  let flat=0;
  const shallow=v=>!sunk[v] || G1[v]-S[v]<15,plain=[];
  for(let v=0;v<N;v++) {
    if(!sunk[v] || !shallow(v)) continue;
    let all=true;
    for(let e=first[v];e<first[v+1];e++) all&&=shallow(to[e]);
    if(all) plain.push(v);
  }
  for(const v of plain) {S[v]=G1[v];sunk[v]=0;flat++;}
  say(flat+' shallow points put back on the ground');
}
// Points where ways meet: point -> [way, index] of all that pass it.
const meets=new Map();
ways.forEach((w,wi)=>{if(!w.rail && !w.shut) w.v.forEach((v,k)=>{if(degree[v]>1) {const l=meets.get(v);if(l) l.push(wi,k);else meets.set(v,[wi,k]);}});});
for(const [v,l] of meets) if(l.length<4) meets.delete(v);
// A way on the ground leans with it. Where the ground falls away beside the place a way comes down to it, the way stays just clear
// of the ground until that is level from side to side, or there would be a step between the piece that leans and the one that does not.
// Done before the junctions are levelled, so side roads follow; done again after it, but then not near a junction.
const clearOf=again=>{
  const stay=new Set(); // what passes under a bridge gets no higher
  for(const c of crossings) for(const v of [c.low].flat()) stay.add(v);
  const lean=(w,k)=>{
    const v=w.v[k],a=w.v[Math.max(0,k-1)],b=w.v[Math.min(w.v.length-1,k+1)],l=Math.hypot(X[b]-X[a],Y[b]-Y[a])||1,nx=-(Y[b]-Y[a])/l*w.half,ny=(X[b]-X[a])/l*w.half;
    return Math.max(...[-1,-.5,.5,1].map(t=>Math.abs(G1[v]-ground1(X[v]+nx*t,Y[v]+ny*t))));
  };
  const near=(w,k)=>{ // a junction with a road within 12 m along the way
    for(const dir of [-1,1]) for(let m=k,len=0;w.v[m]!==undefined && len<1200;m+=dir) {
      if(meets.has(w.v[m]) && meets.get(w.v[m]).some((q,i,l)=>i%2===0 && ways[q]!==w && ways[q].half>=150 && l[i+1]>=0)) return true;
      if(w.v[m+dir]!==undefined) len+=Math.hypot(X[w.v[m+dir]]-X[w.v[m]],Y[w.v[m+dir]]-Y[w.v[m]]);
    }
    return false;
  };
  let kept=0;
  for(let pass=0;pass<6;pass++) {
    const next=new Set();
    for(const w of ways) {
      if(w.rail || w.tunnel || w.shut || w.rank<2) continue;
      for(let k=0;k<w.v.length;k++) {
        const v=w.v[k];
        if(sunk[v] || stay.has(v) || S[v]-G1[v]>DECK_GAP) continue;
        if([w.v[k-1],w.v[k+1]].some(u=>u!==undefined && !sunk[u] && S[u]-G1[u]>DECK_GAP) && lean(w,k)>25 && !(again && near(w,k))) next.add(v);
      }
    }
    for(const v of next) S[v]=G1[v]+DECK_GAP+8;
    kept+=next.size;
    if(!next.size) break;
  }
  say(kept+' points kept clear of ground that falls away beside them');
};
clearOf(false);
// Junctions are level: inside the other road each road keeps that road's height, and only then starts to climb or drop.
{
  const away=(w,k,dir,far)=>{ // the direction a way leaves point k in, and its slope there
    let m=k,len=0;
    while(w.v[m+dir]!==undefined && len<far) {len+=Math.hypot(X[w.v[m+dir]]-X[w.v[m]],Y[w.v[m+dir]]-Y[w.v[m]]);m+=dir;}
    const v=w.v[k],u=w.v[m],d=Math.hypot(X[u]-X[v],Y[u]-Y[v]);
    return d<1?null:{x:(X[u]-X[v])/d,y:(Y[u]-Y[v])/d,slope:(S[u]-S[v])/d};
  };
  const plan=(w,k,dir)=>{ // the landing of way w where it leaves point k: [length, slope]
    const l=meets.get(w.v[k]),own=away(w,k,dir,600);
    let best=null;
    if(l && own) for(let i=0;i<l.length;i+=2) {
      const q=ways[l[i]];
      if(q===w || q.half<150) continue;
      const a=away(q,l[i+1],1,600),b=away(q,l[i+1],-1,600),arm=a??b;
      if(!arm) continue;
      const sin=Math.abs(own.x*arm.y-own.y*arm.x);
      if(sin<.35) continue;
      // One that joins at a slant is still partly inside the other road when its middle has left it.
      const long=landing(q.half+w.half*.7*Math.sqrt(1-sin*sin),sin),v=w.v[k];
      // A road that lies on the ground leans with it, and so must the landing.
      const lies=S[v]===G1[v] && [-1,1].every(d=>{const u=q.v[l[i+1]+d];return u===undefined || S[u]===G1[u];});
      if(lies) {if(!best || long>best[0]) best=[long,Math.max(-.35,Math.min(.35,(ground1(X[v]+own.x*long,Y[v]+own.y*long)-G1[v])/long))];continue;}
      const slope=((a?a.slope*(a.x*own.x+a.y*own.y):0)+(b?b.slope*(b.x*own.x+b.y*own.y):0))/((a?1:0)+(b?1:0));
      if(!best || long>best[0]) best=[long,Math.max(-.08,Math.min(.08,slope))];
    }
    return best;
  };
  const want=new Map();let flat=0;
  const over=new Set(),under=new Set(); // decks may not come down for a junction, nor what passes under them come up
  for(const c of crossings) {if(ways[c.under[0]].tunnel && !dug.has(c.under[0])) continue;for(const v of c.top) over.add(v);for(const v of [c.low].flat()) under.add(v);}
  for(const w of ways) {
    if(w.rail || w.shut || w.passage && !w.v.some(v=>S[v]!==G1[v])) continue;
    if(!w.v.some(v=>S[v]!==G1[v])) continue;
    for(let from=0;from<w.v.length-1;) {
      let upto=from+1;
      while(upto<w.v.length-1 && !meets.has(w.v[upto])) upto++;
      const at=[0];
      for(let k=from+1;k<=upto;k++) at.push(at.at(-1)+Math.hypot(X[w.v[k]]-X[w.v[k-1]],Y[w.v[k]]-Y[w.v[k-1]]));
      const full=at.at(-1),p=plan(w,from,1),q=plan(w,upto,-1);
      const squeeze=Math.min(1,full*(p && q?.9:.8)/Math.max(1,(p?.[0]??0)+(q?.[0]??0)));
      const height=d=>{let k=1;while(k<at.length-1 && at[k]<d) k++;const t=(d-at[k-1])/Math.max(1,at[k]-at[k-1]);return S[w.v[from+k-1]]+(S[w.v[from+k]]-S[w.v[from+k-1]])*t;};
      const shift=(d,end,l)=>{ // how much the landing at one end moves the way, d from that end
        if(!l) return 0;
        const long=l[0]*squeeze,z=S[w.v[end===0?from:upto]],here=x=>height(end===0?x:full-x);
        if(d<=long) return z+l[1]*d-here(d);
        const by=z+l[1]*long-here(long),room=Math.max(100,Math.min(full-long-(end===0?(q?.[0]??0):(p?.[0]??0))*squeeze,Math.max(600,Math.abs(by)/.05)));
        return by*Math.max(0,1-(d-long)/room);
      };
      if(p || q) for(let k=1;k<at.length-1;k++) {
        const v=w.v[from+k],z=S[v]+shift(at[k],0,p)+shift(full-at[k],1,q),free=sunk[v]?Math.min(z,G1[v]):Math.max(z,G1[v]),up=over.has(v)?Math.max(free,S[v]):free,kept=under.has(v)?Math.min(up,S[v]):up;
        if(Math.abs(kept-S[v])>1) want.set(v,kept);
      }
      from=upto;
    }
  }
  for(const [v,z] of want) {S[v]=z;if(sunk[v] && z>=G1[v]-2) sunk[v]=0;flat++;}
  say(flat+' points moved to make junctions level');
}
// No cliffs: where a way got too steep between two points, both give way, the smaller way first.
const ease=()=>{
  const fixed=new Set();
  for(const c of crossings) {if(ways[c.under[0]].tunnel && !dug.has(c.under[0])) continue;for(const v of [...c.top,...[c.low].flat()]) fixed.add(v);}
  const edges=[];
  for(const w of ways) {
    if(w.rail || w.shut) continue;
    const g=w.r.kind==='steps'?1:w.rank<4?.4:.2; // a small street may be this steep where it would otherwise drop before it has left the bigger one
    for(let k=1;k<w.v.length;k++) if(S[w.v[k]]!==G1[w.v[k]] || S[w.v[k-1]]!==G1[w.v[k-1]]) edges.push(w.v[k-1],w.v[k],g*Math.hypot(X[w.v[k]]-X[w.v[k-1]],Y[w.v[k]]-Y[w.v[k-1]])+2);
  }
  const give=v=>fixed.has(v)?0:rank[v]<2?1:rank[v]<4?.2:.1;
  let first=0,left=0;
  for(let pass=0;pass<400;pass++) {
    left=0;
    for(let i=0;i<edges.length;i+=3) {
      const a=edges[i],b=edges[i+1],d=S[b]-S[a],over=Math.abs(d)-edges[i+2];
      if(over<=1) continue;
      const m=give(a),n=give(b);
      if(!(m+n)) continue;
      left++;
      const by=Math.sign(d)*over/(m+n);
      for(const [v,z] of [[a,S[a]+by*m],[b,S[b]-by*n]]) {S[v]=sunk[v]?Math.min(z,G1[v]):Math.max(z,G1[v]);if(sunk[v] && S[v]>=G1[v]-2) sunk[v]=0;}
    }
    if(!pass) first=left;
    if(!left) break;
  }
  say(first+' steep places eased, '+left+' left');
};
ease();
// A path with another height than the street it runs along moves out beside it. (Widths are typical ones, so a path may be drawn in the road.)
const shifted=new Map();
for(let pass=0;pass<3;pass++) {
  const push=new Map();
  overlaps(()=>true,w=>!w.rail && (!w.tunnel || w.dug || w.passage),20,(w,k,t,q,j,u,d)=>{
    if(w.rank>=2 || q.rank<2 || (t>0 && t<1)) return;
    const v=w.v[t?k:k-1],c=q.v[j-1],e=q.v[j],a=w.v[k-1],b=w.v[k];
    if(rank[v]>=2 || Math.abs((X[b]-X[a])*(Y[e]-Y[c])-(Y[b]-Y[a])*(X[e]-X[c]))>.6*Math.hypot(X[b]-X[a],Y[b]-Y[a])*Math.hypot(X[e]-X[c],Y[e]-Y[c])) return;
    const gap=Math.abs(S[v]-S[c]-(S[e]-S[c])*u);
    if(gap<20 || gap>330) return;
    const px=X[c]+(X[e]-X[c])*u,py=Y[c]+(Y[e]-Y[c])*u,out=w.half+q.half+30-d;
    let nx=X[v]-px,ny=Y[v]-py,l=Math.hypot(nx,ny);
    if(l<5) {nx=-(Y[e]-Y[c]);ny=X[e]-X[c];l=Math.hypot(nx,ny);}
    const was=push.get(v);
    if(out>0 && !(was && was[2]>=out)) push.set(v,[nx/l*out,ny/l*out,out]);
  });
  for(const [v,[x,y]] of push) {
    const o=shifted.get(v)??[X[v],Y[v]];
    if(Math.hypot(X[v]+x-o[0],Y[v]+y-o[1])>450) continue;
    shifted.set(v,o);X[v]=Math.round(X[v]+x);Y[v]=Math.round(Y[v]+y);
    const g=ground1(X[v],Y[v]);
    if(S[v]===G1[v] || (!sunk[v] && S[v]<g)) S[v]=g;
    G1[v]=g;
  }
}
ease(); // some are closer to each other now
say(shifted.size+' points of paths moved out of a street');
// Where the ground beside a way with a height of its own is higher than the way, it is dug off, with a slope up to what was there.
{
  // But never from under a road or railway that lies on it, and little from under a path.
  const cut=new Map(),floor=new Map(),rests=new Uint8Array(N);
  const under=(w,a,b,m,fn)=>{
    const dx=X[b]-X[a],dy=Y[b]-Y[a],ll=dx*dx+dy*dy||1;
    for(let j=Math.floor((Math.min(Y[a],Y[b])-m)/L);j<=Math.ceil((Math.max(Y[a],Y[b])+m)/L);j++)
      for(let i=Math.floor((Math.min(X[a],X[b])-m)/L);i<=Math.ceil((Math.max(X[a],X[b])+m)/L);i++) {
        const t=Math.max(0,Math.min(1,((i*L-X[a])*dx+(j*L-Y[a])*dy)/ll)),d=Math.hypot(i*L-X[a]-dx*t,j*L-Y[a]-dy*t);
        if(d<=m) fn(latticeKey(i,j),i,j,t,d);
      }
  };
  const lies=(w,a,b)=>S[a]===G1[a] && S[b]===G1[b] && !w.bridge;
  for(const w of ways) {
    if(w.tunnel || w.shut) continue;
    for(let k=1;k<w.v.length;k++) {
      const a=w.v[k-1],b=w.v[k];
      if(sunk[a] || sunk[b] || !lies(w,a,b)) continue;
      rests[a]=rests[b]=1;
      under(w,a,b,w.half+L*1.2,(key,i,j)=>{const z=(lattice.get(key)??rawAt(i,j))-(w.rail || w.rank>=2?0:50);if(!(floor.get(key)>=z)) floor.set(key,z);});
    }
  }
  for(const w of ways) {
    if(w.tunnel || w.shut) continue;
    for(let k=1;k<w.v.length;k++) {
      const a=w.v[k-1],b=w.v[k];
      if(sunk[a] || sunk[b] || lies(w,a,b)) continue;
      under(w,a,b,w.half+3*L,(key,i,j,t,d)=>{
        const now=lattice.get(key)??rawAt(i,j),top=Math.max(now-300,floor.get(key)??-Infinity,S[a]+(S[b]-S[a])*t-10+Math.max(0,d-w.half-L*.75)*.5);
        if(now>top+1 && !(cut.get(key)<=top)) cut.set(key,top);
      });
    }
  }
  for(const [cx,cy] of [[-120,-11],[84,-30]]) for(let i=0;i<=32;i++) for(let j=0;j<=32;j++) cut.delete(latticeKey(cx*32+i,cy*32+j)); // the dirt parks
  for(const [key,z] of cut) lattice.set(key,Math.round(z));
  for(let v=0;v<N;v++) {
    const g=ground1(X[v],Y[v]);
    if(g===G1[v]) continue;
    if(S[v]===G1[v] && rests[v]) S[v]=g; // one that only touched the ground on its way between two bridges stays up
    else if(sunk[v] && S[v]>g-2) {sunk[v]=0;S[v]=g;}
    G1[v]=g;
  }
  say(cut.size+' ground points dug off beside bridges');
}

clearOf(true);
ease();

const replace=new Map(),holes=[];
const lineOut=(w,from,upto,deck)=>{
  const out=[];
  let last=-1;
  for(let k=from;k<=upto;k++) {
    const v=w.v[k];
    let keep=w.orig[k] || k===from || k===upto;
    if(!keep && deck) { // a new point stays only where the height bends
      let q=k+1;
      while(q<upto && !w.orig[q]) q++;
      const p=w.v[last],r=w.v[q],full=Math.hypot(X[r]-X[p],Y[r]-Y[p])||1;
      for(let m=last+1;m<=q && !keep;m++) {const u=w.v[m];keep=m<=k+1 && Math.abs(S[p]+(S[r]-S[p])*Math.hypot(X[u]-X[p],Y[u]-Y[p])/full-S[u])>4;}
    }
    if(keep) {out.push(deck?[X[v],Y[v],Math.round(S[v])]:[X[v],Y[v]]);last=k;}
  }
  return out;
};
const moved=new Map(); // tile -> pieces of ways that are listed in another tile
const high=[]; // raised pieces and bridges
const low=[],touching=new Map(); // sunk pieces, and which of them pass each point
const stats={raised:0,raisedKm:0,open:0,covered:0,bank:0};
for(const w of ways) {
  const n=w.v.length,put=pieces=>{let m=replace.get(w.f);if(!m) replace.set(w.f,m=new Map());m.set(w.at,pieces);};
  // The game loads what is near, so each piece goes to the tile it starts in (Standedge Tunnel is 5 km long).
  const home=r=>{const t='cell_'+Math.floor(r.pts[0][0]/CELL)+'_'+Math.floor(r.pts[0][1]/CELL)+'.json';return cells.has(t)?t:w.f;};
  if(w.passage && !w.v.some(v=>sunk[v] || S[v]-G1[v]>1)) {const r={...w.r,passage:true};delete r.tunnel;put([r]);continue;}
  if(w.shut) continue;
  const mode=new Uint8Array(n); // per point: 0 on the ground, 1 above it, 2 open cutting, 3 covered
  const room=w.rank>=2?ROOM:ROOM_FOOT;
  for(let k=0;k<n;k++) {const v=w.v[k];mode[k]=sunk[v]?(w.tunnel && G1[v]-S[v]>=room-30?3:2):S[v]-G1[v]>1?1:0;}
  if(w.bridge && !mode.includes(2)) {
    const r={...w.r,pts:lineOut(w,0,n-1,true)};
    put([r]);
    if(!w.rail) high.push({r,f:w.f});
    continue;
  }
  if(!mode.some(Boolean)) {
    const over=w.v.some(v=>shifted.has(v));
    if(w.tunnel || over) {const r={...w.r};if(w.tunnel) r.tunnel=false;if(over) r.pts=lineOut(w,0,n-1,false);put([r]);}
    continue;
  }
  // Each stretch between two points takes the higher number of its ends, except that a roof needs both.
  const kind=k=>{const a=mode[k],b=mode[k+1];return a===3 && b===3?3:a>=2 || b>=2?2:Math.max(a,b);};
  const pieces=[];
  for(let k=0;k<n-1;) {
    let end=k+1;const m=kind(k);
    while(end<n-1 && kind(end)===m) end++;
    const r={...w.r,pts:lineOut(w,k,end,m>0)};
    delete r.tunnel;
    if(w.passage) r.passage=true;
    let len=0;
    for(let i=k+1;i<=end;i++) len+=Math.hypot(X[w.v[i]]-X[w.v[i-1]],Y[w.v[i]]-Y[w.v[i-1]]);
    if(m===1 && !w.rail) high.push({r,f:home(r)});
    if(m===1) {r.raised=true;stats.raised++;stats.raisedKm+=len/1e5;}
    if(m===2) {r.sunk=true;stats.open+=len/100;(stats.by??={})[(w.tunnel?'tunnel ':'')+w.r.kind]=((stats.by??={})[(w.tunnel?'tunnel ':'')+w.r.kind]||0)+Math.round(len/100);holes.push({f:w.f,pts:w.v.slice(k,end+1).map(v=>[X[v],Y[v]]),half:w.half+40});}
    if(m===3) {r.tunnel=true;r.sunk=true;stats.covered+=len/100;}
    if(m>=2) {low.push({r,m,f:home(r),from:w.v[k],upto:w.v[end]});for(let i=k;i<=end;i++) {const v=w.v[i];if(!touching.has(v)) touching.set(v,[]);touching.get(v).push(low.length-1);}}
    pieces.push(r);k=end;
  }
  put(pieces.filter(r=>home(r)===w.f));
  for(const r of pieces) if(home(r)!==w.f) {const f=home(r);if(!moved.has(f)) moved.set(f,[]);moved.get(f).push(r);}
}
// Ends of sunk pieces: 1/2 a tunnel mouth at the first/last point, 4/8 nothing beyond, so the game walls it off.
low.forEach((p,n)=>{
  let ends=0;
  [p.from,p.upto].forEach((v,k)=>{
    const others=touching.get(v).filter(i=>i!==n);
    if(p.m===3 && others.some(i=>low[i].m===2)) ends|=1<<k;
    if(!others.length && G1[v]-S[v]>30) ends|=4<<k;
  });
  if(ends) p.r.ends=ends;
});
// Car park ramps wind over each other with less room than a street has: a lower ceiling there.
for(const c of dives) {
  const gap=Math.min(...c.top.map(v=>S[v]))-Math.max(...c.low.map(v=>S[v]))-30;
  if(gap<(ways[c.under[0]].rank>=2?480:260)) for(const v of c.low) for(const i of touching.get(v)||[]) if(low[i].m===3) low[i].r.room=Math.min(low[i].r.room??480,Math.max(190,Math.round(gap)));
}
// The game builds one tile at a time, so each tile is told of ways in others that touch what it builds: sunk ones that its own
// sunk ways or buildings meet ("below"), raised ones that meet its raised ways ("above"), so that no wall goes up across them,
// and streets under its bridges ("under"), where no pier may stand.
const eachCell=(b,fn)=>{for(let y=Math.floor(b[1]/CELL);y<=Math.floor(b[3]/CELL);y++) for(let x=Math.floor(b[0]/CELL);x<=Math.floor(b[2]/CELL);x++) {const f='cell_'+x+'_'+y+'.json',c=cells.get(f);if(c) fn(c,f);}};
const told={below:new Map(),above:new Map(),under:new Map()};
const tell=(kind,f,r,key)=>{let m=told[kind].get(f);if(!m) told[kind].set(f,m=new Map());m.set(key,r);};
{
  const touch=(a,b)=>a[0]<=b[2] && b[0]<=a[2] && a[1]<=b[3] && b[1]<=a[3];
  for(const p of [...low,...high]) {const b=box(p.r.pts),m=(p.r.width||4)*50+100;p.box=[b[0]-m,b[1]-m,b[2]+m,b[3]+m];}
  for(const [kind,list] of [['below',low],['above',high]]) {
    const at=new Map(); // tile -> pieces that reach into it
    list.forEach((p,i)=>eachCell(p.box,(c,f)=>{let l=at.get(f);if(!l) at.set(f,l=[]);l.push(i);}));
  if(kind==='above') list.forEach((p,i)=>eachCell([p.box[0]-600,p.box[1]-600,p.box[2]+600,p.box[3]+600],(c,f)=>{if(f!==p.f) tell(kind,f,p.r,i);})); // under or beside a bridge no house or tree may stand
    for(const l of at.values()) for(const i of l) for(const j of l) if(list[i].f!==list[j].f && touch(list[i].box,list[j].box)) tell(kind,list[j].f,list[i].r,i);
  }
  low.forEach((p,i)=>eachCell([p.box[0]-CELL,p.box[1]-CELL,p.box[2]+CELL,p.box[3]+CELL],(c,f)=>{
    if(f===p.f) return;
    c.boxes??=c.data.buildings.map(b=>box(b.ring));
    if(c.boxes.some(b=>touch(b,p.box))) tell('below',f,p.r,i);
  }));
  // Streets that cross under a bridge of another tile, and those that run along below a viaduct.
  const streets=new Map(),flat=(v)=>[X[v],Y[v]],side=(a,b,c)=>(b[0]-a[0])*(c[1]-a[1])-(b[1]-a[1])*(c[0]-a[0]);
  const off=(p,a,b)=>{const dx=b[0]-a[0],dy=b[1]-a[1],t=Math.max(0,Math.min(1,((p[0]-a[0])*dx+(p[1]-a[1])*dy)/(dx*dx+dy*dy||1)));return Math.hypot(a[0]+dx*t-p[0],a[1]+dy*t-p[1]);};
  const apart=(a,b,c,d)=>side(a,b,c)*side(a,b,d)<0 && side(c,d,a)*side(c,d,b)<0?0:Math.min(off(a,c,d),off(b,c,d),off(c,a,b),off(d,a,b));
  const street=(f,width,key,pts)=>{for(let j=1;j<pts.length;j++) {const s={f,width,key:key+'_'+j,pts:[pts[j-1].slice(0,2),pts[j].slice(0,2)]};cover(...s.pts,0,b=>{let l=streets.get(b);if(!l) streets.set(b,l=[]);l.push(s);});}};
  for(const q of ways) if(!(q.bridge || q.rail || q.tunnel || q.shut || (q.rank<2 && !/^(cycleway|track)$/.test(q.r.kind)))) street(q.f,q.r.width,q.f+q.at,q.v.map(flat));
  low.forEach((p,i)=>{if(!p.r.tunnel) street(p.f,p.r.width||4,'low'+i,p.r.pts);}); // the open ends of tunnels
  for(const w of ways) {
    if(!w.bridge) continue;
    for(let k=1;k<w.v.length;k++) {
      const a=flat(w.v[k-1]),b=flat(w.v[k]);
      cover(a,b,w.half+1000,at=>{
        const l=streets.get(at);
        if(l) for(const s of l) if(s.f!==w.f && apart(a,b,...s.pts)<w.half+s.width*50+250) tell('under',w.f,{width:s.width,pts:s.pts},s.key);
      });
    }
  }
}
for(const [f,m] of replace) {
  const c=cells.get(f),roads=[];
  c.data.roads.forEach((r,at)=>{const p=m.get(at);if(p) roads.push(...p);else roads.push(r);});
  c.data.roads=roads;c.changed=true;
}
for(const [f,list] of moved) {const c=cells.get(f);c.data.roads.push(...list);c.changed=true;}
for(const [kind,tiles] of Object.entries(told)) for(const [f,m] of tiles) {
  const c=cells.get(f);
  c.data[kind]=[...m.values()].map(r=>({width:r.width||4,...(r.tunnel?{tunnel:true}:{}),...(kind==='below' && /^(footway|path|steps|cycleway|pedestrian)$/.test(r.kind)?{foot:true}:{}),...(r.room?{room:r.room}:{}),pts:r.pts}));
  c.changed=true;
}
say([...moved.values()].flat().length+' pieces moved to the tile they are in');
const corridor=(pts,half)=>{
  const left=[],right=[];
  pts.forEach((p,i)=>{
    const a=pts[Math.max(0,i-1)],b=pts[Math.min(pts.length-1,i+1)],l=Math.hypot(b[0]-a[0],b[1]-a[1])||1,nx=-(b[1]-a[1])/l*half,ny=(b[0]-a[0])/l*half;
    left.push([Math.round(p[0]+nx),Math.round(p[1]+ny)]);right.push([Math.round(p[0]-nx),Math.round(p[1]-ny)]);
  });
  return [...left,...right.reverse()];
};
for(const h of holes) {
  const ring=corridor(h.pts,h.half);
  eachCell(box(ring),c=>{(c.data.cuts??=[]).push(ring);c.changed=true;});
}
// Between two pieces that meet at an angle a corner of ground would be left.
for(const [v,list] of touching) {
  if(new Set(list).size<2 || G1[v]-S[v]<30) continue;
  const half=Math.max(...list.map(i=>(low[i].r.width||4)*50))+40,ring=[];
  for(let k=0;k<8;k++) ring.push([Math.round(X[v]+half*Math.cos((k+.5)*Math.PI/4)),Math.round(Y[v]+half*Math.sin((k+.5)*Math.PI/4))]);
  if(list.some(i=>low[i].m===2)) eachCell(box(ring),c=>{(c.data.cuts??=[]).push(ring);c.changed=true;});
}
// 5. Streets across mapped water that have no bridge there.
{
  const grid=new Map();
  water.forEach((a,k)=>{a.box=box(a.ring);cover([a.box[0],a.box[1]],[a.box[2],a.box[3]],0,q=>{let g=grid.get(q);if(!g) grid.set(q,g=[]);g.push(k);});});
  for(const w of ways) {
    if(w.bridge || w.tunnel || w.rail || w.rank<2) continue;
    let run=[];
    const lay=()=>{
      if(run.length>1) {const ring=corridor(run,w.half+250);stats.bank++;eachCell(box(ring),c=>{c.data.areas.push({id:w.r.id,kind:'bank',ring});c.changed=true;});}
      run=[];
    };
    for(let k=1;k<w.v.length;k++) {
      const a=[X[w.v[k-1]],Y[w.v[k-1]]],b=[X[w.v[k]],Y[w.v[k]]];
      const list=new Set();
      cover(a,b,0,q=>{for(const i of grid.get(q)||[]) list.add(i);});
      if(!list.size) {lay();continue;}
      const n=Math.ceil(Math.hypot(b[0]-a[0],b[1]-a[1])/200);
      for(let s=k===1?0:1;s<=n;s++) {
        const x=Math.round(a[0]+(b[0]-a[0])*s/n),y=Math.round(a[1]+(b[1]-a[1])*s/n);
        let wet=false;
        for(const i of list) {const q=water[i].box;if(x>=q[0] && x<=q[2] && y>=q[1] && y<=q[3] && inside(water[i].ring,x,y)) {wet=true;break;}}
        if(wet) run.push([x,y]);else lay();
      }
    }
    lay();
  }
}
say(JSON.stringify(stats.by));say(stats.raised+' raised pieces ('+stats.raisedKm.toFixed(1)+' km), '+Math.round(stats.open)+' m of open cutting, '+Math.round(stats.covered)+' m under cover, '+stats.bank+' streets across water');

// ---------------------------------------------------------------- check, then save
const tight=[];
const title=w=>w.r.name||w.r.ref||w.r.kind;
for(const c of bridges) {const room=Math.min(...c.top.map(v=>S[v]))-S[c.low];if(room<roomFor(ways[c.under[0]])-60) tight.push([Math.round(room),title(ways[c.over[0]])+' over '+title(ways[c.under[0]])+(plain[c.low]?' plain':'')+' low '+Math.round(Z[c.low]-G0[c.low])+'/'+Math.round(S[c.low]-G0[c.low])+' top '+Math.round(Math.min(...c.top.map(v=>Z[v]-G0[v]))),place(c.x,c.y)]);}
say(tight.length+' bridges with little room under them '+JSON.stringify(tight.sort((a,b)=>a[0]-b[0]).slice(0,12)));
let tall=0,tallAt='';
for(let v=0;v<N;v++) if(S[v]-G1[v]>tall) {tall=S[v]-G1[v];tallAt=place(X[v],Y[v]);}
say('highest deck '+Math.round(tall)+' cm above the ground at '+tallAt);
const works=Buffer.alloc(12+lattice.size*12);
works.write('MREW',0);works.writeUInt32LE(1,4);works.writeUInt32LE(lattice.size,8);
let o=12;
for(const [key,z] of [...lattice].sort((a,b)=>a[0]-b[0])) {
  const i=Math.floor(key/100000)-50000,j=key%100000-50000;
  works.writeInt32LE(i,o);works.writeInt32LE(j,o+4);works.writeInt32LE(Math.round(z-rawAt(i,j)),o+8);o+=12;
}
let changed=0;
if(!DRY && !existsSync(OUT)) mkdirSync(OUT,{recursive:true});
for(const [f,c] of cells) {if(!c.changed) continue;changed++;if(!DRY) writeFileSync(join(OUT,f),JSON.stringify(c.data)+c.end);}
if(!DRY) writeFileSync(join(OUT,'earthworks.bin'),works);
say((DRY?'would change ':'changed ')+changed+' cells; earthworks '+Math.round(works.length/1024)+' KB');
