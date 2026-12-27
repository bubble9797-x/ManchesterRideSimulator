// Streamable public road features. Do not export source attributes or user data.
import {readFileSync,writeFileSync,existsSync} from 'node:fs';
import {toLocal} from './geo.mjs';
import assert from 'node:assert/strict';

const types=['hump','bump','cushion','cover','drain','bollard'];
const file=name=>new URL('../../Content/GeoData/'+name,import.meta.url);
const points=[], seen=new Set(), counts=types.map(()=>0);
for(const f of JSON.parse(readFileSync(process.argv[2],'utf8')).features){
  const kind=types.indexOf(f.properties.type);
  if(kind<0 || f.geometry.type!=='Point') continue;
  const [lon,lat]=f.geometry.coordinates;
  const {east,north}=toLocal(lat,lon);
  const x=Math.round(east*100), y=Math.round(-north*100);
  assert(Number.isSafeInteger(x)&&Number.isSafeInteger(y));
  const key=[x,y,kind].join(',');
  if(seen.has(key)||!existsSync(file('cell_'+Math.floor(x/25600)+'_'+Math.floor(y/25600)+'.json')))continue;
  seen.add(key);
  points.push([x,y,kind]);
  counts[kind]++;
}
assert(counts.every(n=>n>0),'Missing street feature class');
const data=JSON.stringify({credit:'© OpenStreetMap contributors, ODbL 1.0',version:1,types,points});
console.log(Object.fromEntries(types.map((t,i)=>[t,counts[i]])));
if(process.argv.includes('--check')) assert.equal(readFileSync(file('street_details.json'),'utf8').trim(),data);
else writeFileSync(file('street_details.json'),data+'\n');
