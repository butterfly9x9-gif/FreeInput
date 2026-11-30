import {createRequire} from 'node:module';
import assert from 'node:assert/strict';
const require=createRequire(new URL('../frontend/spike/package.json',import.meta.url));
const {build}=require('esbuild');
const result=await build({stdin:{contents:"export * from './frontend/spike/src/product/stickRingModel';export * from './frontend/spike/src/product/stickRingGeometry';",resolveDir:process.cwd(),loader:'ts'},bundle:true,write:false,format:'esm',platform:'node'});
const {ringDefaults,ringMembers,validateStickRings,splitRing,partitionRing,constrainRingSector}=await import('data:text/javascript;base64,'+Buffer.from(result.outputFiles[0].text).toString('base64'));
const r={...ringDefaults(),enabled:true,sectors:[{id:0,center:0,width:360,target:'key:Shift'},{id:1,center:90,width:90,target:'key:E'}]};
assert.deepEqual(ringMembers(r,[.79,0]),[]);assert.deepEqual(ringMembers(r,[.8,0]),[0,1]);assert.deepEqual(ringMembers(r,[1,0]),[0,1]);assert.deepEqual(ringMembers(r,[0,1]),[0]);assert.deepEqual(ringMembers({...r,outer:90},[.9,0]),[]);assert.deepEqual(ringMembers({...r,enabled:false},[1,0]),[]);assert.deepEqual(ringMembers(r,[1,1]),[0,1]);
assert.equal(validateStickRings({LS:r}).length,1);assert.ok(validateStickRings({LS:{...r,inner:100}}).length>0);assert.ok(validateStickRings({LS:{...r,sectors:[r.sectors[0],r.sectors[0]]}}).length>0);
console.log('PASS annular boundary/overlap/disabled/diagonal preview and validation');

const split=splitRing({...r,sectors:[r.sectors[0]]},0);
assert.equal(validateStickRings({LS:split}).length,0);
for(let a=0;a<360;a+=.25)assert.equal(ringMembers(split,[Math.sin(a*Math.PI/180),Math.cos(a*Math.PI/180)]).length,1);
assert.equal(validateStickRings({LS:constrainRingSector(split,0,{width:360})}).length,0);
const four=partitionRing([0,90,180,270].map((center,id)=>({id,center,width:90,target:''})));
assert.deepEqual(four.map(s=>s.width),[90,90,90,90]);
const migrated={...r,sectors:partitionRing(r.sectors)};assert.equal(validateStickRings({LS:migrated}).length,0);
console.log('PASS splitting, shared edges, overlap clamping and directional defaults');
