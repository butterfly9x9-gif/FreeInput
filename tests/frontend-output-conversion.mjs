import assert from 'node:assert/strict';
import {createRequire} from 'node:module';
import {writeFileSync,mkdirSync} from 'node:fs';
import {resolve,join} from 'node:path';
import {pathToFileURL} from 'node:url';
const output=resolve(process.argv[2] ?? 'build/output-conversion-tests');
const require=createRequire(new URL('../frontend/spike/package.json',import.meta.url));
const {build}=require('esbuild');
const result=await build({stdin:{contents:`export {initial,parseDraft,validate} from './frontend/spike/src/product/model';export {conversionRows,conversionChoices} from './frontend/spike/src/product/capabilities';export {convertOutput,removeMapping} from './frontend/spike/src/product/outputConversion';export {readRecovery} from './frontend/spike/src/product/draftRecovery';`,resolveDir:process.cwd()},bundle:true,write:false,format:'esm',platform:'node',define:{'import.meta.env.MODE':'"production"'}});
mkdirSync(output,{recursive:true});writeFileSync(join(output,'bundle.mjs'),result.outputFiles[0].text);
const {initial,parseDraft,validate,conversionRows,conversionChoices,convertOutput,removeMapping,readRecovery}=await import(pathToFileURL(join(output,'bundle.mjs')).href);
const source=structuredClone(initial);Object.assign(source,{name:'conversion regression',output:'DualSense Edge',counts360:5000,gyroEnabled:true,buttons:{L2:[{id:'lt',type:'press',target:'pad:lt',ms:200,triggerOutput:{start:10,end:95,hysteresis:3}}],R2:[{id:'rt',type:'press',target:'pad:rt',ms:200,triggerOutput:{start:10,end:95,hysteresis:3}}]}});
source.routes.quaternion='imu:virtual';source.routes.simple='imu:virtual';source.aim.quaternion.imuMode='直接穿透';
const original=JSON.stringify(source),cases=[];
const add=(name,draft,start)=>{assert.deepEqual(validate(draft),[],name);cases.push({name,draft,start})};
for(const threshold of [1,50,99]){
 const sw=convertOutput(source,'Switch Pro','物理位置',{},threshold);assert.equal(JSON.stringify(source),original);
 assert.equal(sw.buttons.L2[0].conversion.threshold,threshold);assert.equal(sw.buttons.L2[0].triggerOutput.start,threshold);
 assert.equal(sw.routes.quaternion,'imu:virtual');add('switch-'+threshold,sw,threshold);
 for(const output of ['DualShock 4','DualSense Edge']){const d=convertOutput(sw,output,'物理位置',{},threshold);assert.equal(d.buttons.L2[0].conversion,undefined);add('roundtrip-'+output+'-'+threshold,d,threshold)}
}
const legacy=structuredClone(source);for(const b of Object.values(legacy.buttons).flat())b.conversion={kind:'threshold',threshold:50};
for(const output of ['DualShock 4','Switch Pro','DualSense Edge']){const d=structuredClone(legacy);d.output=output;cases.push({name:'legacy-conflict-'+output,draft:d,start:50})}
const repaired=parseDraft(JSON.stringify({schema:'mapper-ux-demo/2.1',draft:legacy}));assert.equal(repaired.buttons.L2[0].triggerOutput.start,50);
const recovered=readRecovery({getItem:()=>JSON.stringify({id:'recovered',revision:'r1',saved:original,draft:legacy})});assert.equal(recovered.draft.buttons.L2[0].triggerOutput.start,50);
const rows=conversionRows(source,'Xbox One','物理位置');assert.equal(rows.filter(r=>r.id.startsWith('route:')).length,1);assert(!rows.some(r=>r.before.includes('quaternion')||r.before.includes('simple')));
const route=rows.find(r=>r.id.startsWith('route:'));assert(conversionChoices(source,route,'Xbox One').every(t=>t.kind==='stick'||t.id==='mouse:move'));
const disabled=convertOutput(source,'Xbox One','物理位置',{[route.id]:removeMapping},50);assert.equal(disabled.gyroEnabled,false);add('remove-gyro',disabled,10);
const mouse=convertOutput(source,'Xbox One','物理位置',{[route.id]:'mouse:move'},50);assert.equal(mouse.aim.quaternion.imuMode,'匹配游戏空间');add('gyro-to-mouse',mouse,10);
const dormant=structuredClone(source);dormant.gyroEnabled=false;assert(!conversionRows(dormant,'Xbox One','物理位置').some(r=>r.id.startsWith('route:')));
const extra=structuredClone(source);extra.buttons.BackL=[{id:'back',type:'press',ms:200,target:'pad:back-left'}];extra.touchPassthrough=true;
const removed=convertOutput(extra,'Switch Pro','物理位置',{back:removeMapping,'touch-passthrough':removeMapping,lt:removeMapping,rt:removeMapping},50);assert.equal(removed.buttons.BackL.length,0);assert.equal(removed.touchPassthrough,false);assert.equal(extra.buttons.BackL.length,1);add('remove-incompatible-and-lossy',removed,null);
assert.throws(()=>convertOutput(extra,'Switch Pro','物理位置',{},50),/请选择|请为/);
const retargeted=convertOutput(extra,'DualShock 4','物理位置',{back:'key:Q'},50);assert.equal(retargeted.buttons.BackL[0].target,'key:Q');add('replace-back-button',retargeted,10);
mkdirSync(output,{recursive:true});writeFileSync(join(output,'cases.json'),JSON.stringify(cases));
console.log(`PASS output conversion, ${cases.length} compiler cases; threshold consistency, legacy import/recovery, explicit removal, source preservation, active gyro filtering and retargeting`);

