// node test_traffic.mjs <candidate> [pre-upgrade graph]. Verify every existing route and cost.
import {readFileSync} from 'node:fs';
import assert from 'node:assert/strict';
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
let roundabouts=0, widths=0, speeds=0, bridges=0;
const bridgePoints=new Set();
for(let i=0;i<edges;++i,offset+=28){
  const flags=data.readUInt32LE(offset+24);
  if(old) {
    assert(data.subarray(offset,offset+24).equals(old.subarray(offset,offset+24)), 'edge or cost change '+i);
    assert.equal(flags&0xff01,old.readUInt32LE(offset+24)&0xff01,'direction or road type change '+i);
  }
  if(flags&2) roundabouts++;
  if(flags&4) {
    bridges++;
    const first=data.readUInt32LE(offset+8), len=data.readUInt32LE(offset+12);
    for(let k=first;k<first+len;k++)bridgePoints.add(k);
  }
  if((flags>>>16)&255) widths++;
  if(flags>>>24)speeds++;
}
assert.equal(data.toString('ascii',offset,offset+4),'MRDZ');
const decks=data.readUInt32LE(offset+4);
offset+=8;
for(let i=0;i<decks;++i,offset+=8){
  assert(bridgePoints.delete(data.readUInt32LE(offset)),'duplicated or misplaced sample');
  assert(Number.isFinite(data.readFloatLE(offset+4)));
}
assert.equal(offset,data.length);
assert(roundabouts && widths && speeds && bridges && decks);
console.log(JSON.stringify({nodes,points,edges,roundabouts,widths,speeds,bridges,decks,compared:!!old}));
