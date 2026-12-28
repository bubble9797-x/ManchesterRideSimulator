// node test_traffic.mjs <candidate> [pre-upgrade graph]. Verify every existing route and cost.
import {readFileSync} from 'node:fs';
import assert from 'node:assert/strict';
import {fileURLToPath} from 'node:url';
import {loadTerrain} from './terrain.mjs';
const data=readFileSync(process.argv[2]);
const old=process.argv[3]?readFileSync(process.argv[3]):null;
assert.equal(data.toString('ascii',0,4),'MRRT');
assert.equal(data.readUInt32LE(4),1);
const nodes=data.readUInt32LE(8);
let offset=12+nodes*8;
const points=data.readUInt32LE(offset);
offset+=4+points*8;
const edges=data.readUInt32LE(offset);
offset+=4;
if (old) assert(data.subarray(0,offset).equals(old.subarray(0,offset)), 'node or shape changes');
let roundabouts=0, widths=0, speeds=0, bridges=0, below=0, motorways=0;
const pointsAt=12+nodes*8+4, sunk=new Set();
for(let i=0;i<edges;++i,offset+=28){
  const flags=data.readUInt32LE(offset+24);
  if(old) {
    assert(data.subarray(offset,offset+24).equals(old.subarray(offset,offset+24)), 'edge or cost change '+i);
    assert.equal(flags&0xff01,old.readUInt32LE(offset+24)&0xff01,'direction or road type change '+i);
  }
  if(flags&2) roundabouts++;
  if(flags&4) bridges++;
  if((flags>>>8&255)===8) {motorways++;assert(flags&1,'a motorway that runs both ways');}
  if(flags>>>31) { // an underpass or its ramp: useless without heights
    below++;
    const first=data.readUInt32LE(offset+8), len=data.readUInt32LE(offset+12);
    for(let k=first;k<first+len;k++)sunk.add(k);
  }
  if((flags>>>16)&255) widths++;
  if((flags>>>24)&127)speeds++;
}
assert.equal(data.toString('ascii',offset,offset+4),'MRDZ');
const decks=data.readUInt32LE(offset+4);
offset+=8;
const T=loadTerrain(fileURLToPath(new URL('../../Content/GeoData/terrain.bin',import.meta.url))), seen=new Uint8Array(points);
for(let i=0;i<decks;++i,offset+=8){
  const at=data.readUInt32LE(offset), z=data.readFloatLE(offset+4);
  assert(at<points && !seen[at],'duplicated or misplaced sample');
  seen[at]=1; sunk.delete(at);
  const above=z-T.groundZ(data.readInt32LE(pointsAt+at*8),data.readInt32LE(pointsAt+at*8+4));
  assert(above>-3000 && above<4500,'a height '+above+' cm from the ground at sample '+i);
}
assert.equal(sunk.size,0,'an underpass without heights');
assert.equal(offset,data.length);
assert(roundabouts && widths && speeds && bridges && below && motorways && decks);
console.log(JSON.stringify({nodes,points,edges,roundabouts,widths,speeds,bridges,below,motorways,decks,compared:!!old}));
