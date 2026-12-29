process.on('uncaughtException',e=>{console.error(e.message);process.exit(1)});
import {createRequire} from 'node:module';
import assert from 'node:assert/strict';
const require=createRequire(new URL('../frontend/spike/package.json',import.meta.url));
const {build}=require('esbuild');
globalThis.localStorage={getItem:()=>null};
const result=await build({stdin:{contents:`export {mappingSupport,inputKind} from './frontend/spike/src/product/capabilities';export {devices,initial,parseDraft} from './frontend/spike/src/product/model';`,resolveDir:process.cwd(),loader:'ts'},define:{'import.meta.env.MODE':'"production"'},bundle:true,write:false,format:'esm',platform:'node'});
const m=await import('data:text/javascript;base64,'+Buffer.from(result.outputFiles[0].text).toString('base64'));
m.devices.push({id:'generic-scalar-test',name:'Generic HID',controls:[{id:'axis_alpha',label:'轴 1',kind:'axis',source:'axis',channel:0},{id:'axis_beta',label:'轴 2',kind:'axis',source:'axis',channel:1}]});
for(const target of ['key:W','mouse:left','mouse:move','pad:left-stick-x','pad:lt'])assert.notEqual(m.mappingSupport('axis_alpha',target,'DualShock 4','generic-scalar-test').level,'blocked',target);
assert.equal(m.mappingSupport('Pair:axis_alpha:axis_beta','key:W','DualShock 4','generic-scalar-test').level,'direction');
const d=structuredClone(m.initial);d.buttons={LSX:[{id:'scalar',type:'press',ms:200,target:'key:W',axisMapping:{domain:'signed',direction:-1,threshold:50,release:40,speed:500,component:'x'}}]};
assert.equal(m.parseDraft(JSON.stringify({schema:'mapper-ux-demo/2.1',draft:d})).buttons.LSX[0].axisMapping.direction,-1);
console.log('PASS arbitrary HID axes, custom XY digital regions, axis settings profile roundtrip');

