// Builds the central shuttle from the existing OSM-derived light rail ways, no network access.
// Direction, dwell points and timetable are an artistic game service, not travel information.
import {readFileSync,writeFileSync,existsSync} from 'node:fs';
import {fileURLToPath} from 'node:url';
import {join} from 'node:path';
import assert from 'node:assert/strict';
const dir=fileURLToPath(new URL('../../Content/GeoData/',import.meta.url));
const pieces=[];
for(let x=-2;x<=5;x++) for(let y=-2;y<=2;y++) {
  const path=join(dir,'cell_'+x+'_'+y+'.json');
  if(!existsSync(path)) continue;
  for(const r of JSON.parse(readFileSync(path)).roads||[]){
    if(!r.tunnel && !r.bridge && /^(railway:light_rail|railway:tram)$/.test(r.kind)) pieces.push(r);
  }
}
const distance=(a,b)=>Math.hypot(a[0]-b[0],a[1]-b[1]);
function path(start,ids,stops) {
  let end=start;
  const points=[start];
  for(const id of ids){
    const r=pieces.find(p=>p.id===id && distance(p.pts[0],end)<30);
    assert(r,'Track no longer connected at way '+id+'. Review the newer geography before rebuilding.');
    for(const p of r.pts.slice(1)){
      assert(distance(end,p)<20000);
      if(distance(end,p)>1) points.push(p.slice(0,2));
      end=p;
    }
  }
  const chainage=stops.map(stop=>{
  let length=0,centre=0,nearest=Infinity;
  for(let i=1;i<points.length;i++){
    const a=points[i-1],b=points[i],l=distance(a,b);
    const t=Math.max(0,Math.min(1,((stop[0]-a[0])*(b[0]-a[0])+(stop[1]-a[1])*(b[1]-a[1]))/(l*l)));
    const d=distance(stop,[a[0]+t*(b[0]-a[0]),a[1]+t*(b[1]-a[1])]);
    if(d<nearest){nearest=d;centre=Math.round(length+t*l);}
    length+=l;
  }
  assert(nearest<100 && centre>10000 && length-centre>10000);
  console.log(points.length,'points',Math.round(length/100),'metres, stop at',centre/100);
  return centre;
  });
  assert(chainage[1]-chainage[0]>10000);
  return {ways:ids,points,centre:chainage[0],second:chainage[1]};
}
const routes=[
  path([3523,23316],[1460574145,481609203,1460568806,22961321,22961321,1460568802,22961327,205196843,205196843,1460743932,40609959,40609959,396387468],[[11290,12577],[52687,-10206]]),
  path([74237,11813],[135976461,396387469,396387469,1460743933,1460743933,1460743930,75636670,1460568801,360725407,360725407,1460568804,1460574144,746241388],[[51677,-10079],[13423,12179]])
];
const json=JSON.stringify({credit:"© OpenStreetMap contributors, ODbL 1.0",routes})+'\n';
const target=join(dir,'tram_routes.json');
if(process.argv.includes('--check'))assert.equal(readFileSync(target,'utf8').trim(),json.trim());
else writeFileSync(target,json);
