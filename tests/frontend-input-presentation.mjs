import {createRequire} from 'node:module';
import {readFile} from 'node:fs/promises';
import assert from 'node:assert/strict';
const require=createRequire(new URL('../frontend/spike/package.json',import.meta.url));
const {build}=require('esbuild');
const result=await build({entryPoints:[new URL('../frontend/spike/src/product/inputPresentation.ts',import.meta.url).pathname.slice(1)],bundle:true,write:false,format:'esm',platform:'node'});
const {presentInput}=await import('data:text/javascript;base64,'+Buffer.from(result.outputFiles[0].text).toString('base64'));
const fixtures=JSON.parse((await readFile(process.argv[2],'utf8')).replace(/^\uFEFF/,''));
let checks=0;
for(const f of fixtures){
 for(const c of f.controls){
  const u={instance:1,buttons:[],presses:[],axes:[],hats:[],gyro:[1,2,3],accel:[0,9.8,0],touches:[]};
  if(c.source==='button'){u.buttons[c.channel]=1;u.presses[c.channel]=3;}
  if(c.source==='hat')u.hats[c.channel]=c.mask;
  if(c.source==='axis'){u.axes[c.channel]=32767;if(c.kind==='stick')u.axes[c.channelY]=-32768;}
  const snapshot=presentInput('device',f.controls,u);
  if(c.kind==='digital'){assert(snapshot.buttons.includes(c.id),f.driver+': '+c.id);if(c.source==='button')assert.equal(snapshot.pressCounts[c.id],3);}
  if(c.kind==='stick'){assert(snapshot.sticks[c.id][0]>.99);assert.equal(snapshot.sticks[c.id][1],1);}
  if(c.kind==='trigger')assert.equal(snapshot.triggers[c.id==='R2'?1:0],1);
  u.buttons=[];u.hats=[];assert.equal(presentInput('device',f.controls,u).buttons.length,0);
  checks++;
 }
}
console.log(`PASS ${checks} individual controls: presses, releases, stick orientation, trigger range across ${fixtures.length} families`);
