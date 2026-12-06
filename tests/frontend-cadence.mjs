import {createRequire} from 'node:module';
import assert from 'node:assert/strict';
const require=createRequire(new URL('../frontend/spike/package.json',import.meta.url));
const {build}=require('esbuild');
const result=await build({entryPoints:['frontend/spike/src/product/inputPresentation.ts'],bundle:true,write:false,format:'esm',platform:'node'});
const {presentInput}=await import('data:text/javascript;base64,'+Buffer.from(result.outputFiles[0].text).toString('base64'));
const u={instance:1,buttons:[],presses:[],axes:[],hats:[],gyro:[0,0,0],accel:[0,0,0],touches:[]};
for(const cadence of [{state:'detecting'},{state:'remembered',hz:1000},{state:'confirmed',hz:600}]){
 assert.deepEqual(presentInput('device',[],{...u,cadence}).cadence,cadence);
}
assert.equal(presentInput('device',[],u).cadence,undefined);
const prepared={state:'confirmed',hz:1000,reportHz:1000,timeline:{state:'confirmed',hz:1000}};
assert.deepEqual(presentInput('unrelated-device',[],{...u,cadence:prepared}).cadence,prepared);
console.log('CADENCE_PRESENTATION_PASS: pending, remembered and fixed cadence survive source presentation; input preview invents no rate');
