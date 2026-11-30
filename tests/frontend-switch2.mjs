import assert from 'node:assert/strict';
import {createRequire} from 'node:module';
import {writeFileSync,mkdirSync} from 'node:fs';
import {resolve,join} from 'node:path';
import {pathToFileURL} from 'node:url';
const output=resolve(process.argv[2] ?? 'build/switch2-tests');
const require=createRequire(new URL('../frontend/spike/package.json',import.meta.url));
const {build}=require('esbuild');
const result=await build({stdin:{contents:`export {outputName} from "./frontend/spike/src/product/outputName";export {initial,validate} from './frontend/spike/src/product/model';export {defaultPosture} from './frontend/spike/src/product/postureModel';export {outputNames,padTargets,conversionRows,conversionChoices} from './frontend/spike/src/product/capabilities';export {convertOutput,removeMapping} from './frontend/spike/src/product/outputConversion';export {supportsImu,supportsTouch} from './frontend/spike/src/product/AimSettings';export {presentOutput} from './frontend/spike/src/product/OutputMonitor';export {default as descriptors} from './frontend/spike/src/product/outputDescriptors.json';`,resolveDir:process.cwd()},bundle:true,write:false,format:'esm',platform:'node',define:{'import.meta.env.MODE':'"production"'}});
mkdirSync(output,{recursive:true});writeFileSync(join(output,'bundle.mjs'),result.outputFiles[0].text);
const m=await import(pathToFileURL(join(output,'bundle.mjs')).href);
assert.deepEqual(m.outputNames,['Xbox 360','Xbox One','Switch Pro','DualSense Edge','DualShock 4','Switch 2','仅键鼠']);
assert.deepEqual(m.outputNames.map(m.outputName),['Xbox 360','Xbox One','Switch Pro','DualSense Edge','DualShock 4','Switch 2 Pro','无']);
assert(m.supportsImu('Switch 2')&&!m.supportsTouch('Switch 2'));
const targets=m.padTargets('Switch 2');assert.equal(targets.length,23);assert.equal(targets.find(t=>t.id==='pad:back-left').label,'GL');assert.equal(targets.find(t=>t.id==='pad:back-right').label,'GR');assert.equal(targets.find(t=>t.id==='pad:lt').kind,'digital');
const expected={south:'face_b',east:'face_a',west:'face_y',north:'face_x','back-left':'paddle_p2','back-right':'paddle_p1',c:'misc1',system:'home',capture:'capture',up:'dpad_up',down:'dpad_down',left:'dpad_left',right:'dpad_right'};
for(const [id,semantic] of Object.entries(expected)){
 const s=m.presentOutput({fields:[[...m.descriptors['Switch 2'][semantic],1]],keys:[],mouse:[],motion:[0,0]},'Switch 2');assert.deepEqual(s.buttons,['pad:'+id]);
}
const d=structuredClone(m.initial);Object.assign(d,{output:'DualSense Edge',gyroEnabled:true,buttons:{BackL:[{id:'rear',type:'press',target:'pad:back-left',ms:200}],L2:[{id:'lt',type:'press',target:'pad:lt',ms:200}],R2:[{id:'rt',type:'press',target:'pad:rt',ms:200}]}});d.routes[d.gyro.module]='imu:virtual';
const before=JSON.stringify(d);const converted=m.convertOutput(d,'Switch 2','位置优先',{},50);assert.deepEqual(m.validate(converted),[]);assert.equal(converted.buttons.BackL[0].target,'pad:back-left');assert.equal(converted.buttons.L2[0].triggerOutput.start,50);assert.equal(JSON.stringify(d),before);
converted.buttons.Cross=[{id:'c',type:'press',target:'pad:c',ms:200}];const rows=m.conversionRows(converted,'Xbox One','位置优先');assert(rows.some(r=>r.id==='c'&&r.level==='无法支持'));
const choices=Object.fromEntries(rows.filter(r=>!r.to).map(r=>[r.id,m.removeMapping]));const back=m.convertOutput(converted,'Xbox One','位置优先',choices,50);assert.deepEqual(m.validate(back),[]);assert.equal(back.buttons.Cross.length,0);
const posture=structuredClone(converted);posture.gyro.postureMode=true;posture.posture=m.defaultPosture();posture.buttons={};
['pad:up','pad:down','pad:left','pad:right','pad:back-left','pad:c'].forEach((target,i)=>Object.assign(Object.values(posture.posture.bindings)[i],{enabled:true,target}));assert.deepEqual(m.validate(posture),[]);
const axes=structuredClone(converted);axes.gyroEnabled=false;axes.buttons={LS:[{id:'lx',type:'press',target:'pad:right-stick-x',ms:200}],RSY:[{id:'ry',type:'press',target:'pad:left-stick-y',ms:200}]};assert.deepEqual(m.validate(axes),[]);
writeFileSync(join(output,'cases.json'),JSON.stringify([{name:'switch2-converted',draft:converted,start:50},{name:'switch2-return',draft:back},{name:'switch2-posture',draft:posture},{name:'switch2-axes',draft:axes}],null,2));
console.log('PASS Switch 2 seven choices, GL/GR/C, physical face positions, digital D-pad telemetry, IMU capability and round-trip conversion');
