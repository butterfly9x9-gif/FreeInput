import {build} from 'esbuild';
import {writeFile,unlink} from 'node:fs/promises';
const file=new URL('./.output-controls-check.mjs',import.meta.url);
const result=await build({stdin:{contents:`import React from 'react';import {renderToStaticMarkup} from 'react-dom/server';import {OutputPicker} from './src/product/OutputPicker';import {padTargets,mappingSupport,outputNames} from './src/product/capabilities';import assert from 'node:assert/strict';import {writeFileSync} from 'node:fs';import {DeviceVisual} from './src/product/DeviceVisual';import {ControllerArt} from './src/product/ControllerArt';import {devices,inputControls} from './src/product/model';import {controlVisual} from './src/product/controlVisuals';import {controlSlot} from './src/product/deviceAssets';
assert.equal(padTargets('DualSense Edge').length,25);
const ids=['pad:ls','pad:rs','pad:back-left','pad:back-right'];
const html=renderToStaticMarkup(<OutputPicker output="DualSense Edge" value="" onSelect={()=>{}}/>);
for(const id of ids){const tag=html.split('data-control="'+id+'"')[0].split('<g').at(-1);assert(tag.includes('role="button"')&&tag.includes('tabindex="0"'),id+' focusable diagram');assert(html.includes('data-control="'+id+'"'),id+' diagram');assert(padTargets('DualSense Edge').some(t=>t.id===id),id+' list');}
for(const label of ['L3','R3','左背键','右背键'])assert(html.includes('>'+label+'<'),label+' visible');assert.equal(padTargets('Xbox One').find(t=>t.id==='pad:ls').label,'LS');
assert(!padTargets('DualShock 4').some(t=>t.id==='pad:back-left'));
for(const direction of ['up','right','down','left']){assert.equal(mappingSupport('Cross','pad:'+direction,'DualSense Edge').level,'direct');assert.equal(mappingSupport(direction[0].toUpperCase()+direction.slice(1),'key:A','DualSense Edge').level,'direct');}
const pairs={Cross:'south',Circle:'east',Square:'west',Triangle:'north',Up:'up',Right:'right',Down:'down',Left:'left',L1:'lb',R1:'rb',L2:'lt',R2:'rt',LS:'left-stick',RS:'right-stick',L3:'ls',R3:'rs',View:'view',Menu:'menu',PS:'system',Mute:'mute',FnL:'fn-left',FnR:'fn-right',BackL:'back-left',BackR:'back-right',Touch:'touch'};
const findArt=(node)=>{if(!node||typeof node!=='object')return; if(node.type===ControllerArt)return node;for(const child of React.Children.toArray(node.props?.children)){const found=findArt(child);if(found)return found;}};
const def=devices.find(d=>d.id==='dse');const saved={...def};
try {for(const real of [false,true])for(const touch of [false,true]){
 def.touch=touch;def.back=!real;def.controls=real?Object.keys(pairs).filter(id=>touch||id!=='Touch').map(id=>({id,label:id,kind:'digital'})):undefined;
 assert.equal(inputControls(def).length,touch?25:24);
 const art=findArt(DeviceVisual({device:'dse'}));assert(art);
 assert.equal(art.props.controls.some(c=>c.id==='Touch'),touch);
 const inputMarkup=renderToStaticMarkup(art);
 for(const [input,target] of Object.entries(pairs)){
  if(input==='Touch'&&!touch)continue;
  const source=art.props.controls.find(c=>c.id===input);assert(source,input+' input capability');
  const dest=padTargets('DualSense Edge').find(t=>t.id==='pad:'+target);assert(dest,target+' output list');
  const left=controlVisual(source,'dualsense-edge'),right=controlVisual({...dest,name:dest.label},'dualsense-edge');
  assert.deepEqual([left.shape,left.x,left.y,left.label],[right.shape,right.x,right.y,right.label],input+' visual parity');
  assert(inputMarkup.includes('data-control="'+input+'"'));assert(html.includes('data-control="pad:'+target+'"'));
 }
 // A real capability subset must not grow back demo controls.
 if(real){def.controls=def.controls.filter(c=>c.id!=='FnL');assert(!findArt(DeviceVisual({device:'dse'})).props.controls.some(c=>c.id==='FnL'));}
}}finally{Object.assign(def,saved);}
const oldStorage=globalThis.localStorage;
try{globalThis.localStorage={getItem:key=>key==='mapper-control-layout-v2:input:dse'?JSON.stringify({BackL:[10,-5]}):null};
 const moved=renderToStaticMarkup(findArt(DeviceVisual({device:'dse'})));
 assert(moved.includes('transform="translate(10 -5)" data-drag-group="BackL"'),'saved user drag preserved');
 assert(!html.includes('translate(10 -5)'),'input drag does not move output');
}finally{globalThis.localStorage=oldStorage;}
assert(padTargets('DualShock 4').some(t=>t.id==='pad:system'));
for(const output of outputNames.filter(n=>n!=='DualSense Edge'))assert(!padTargets(output).some(t=>['pad:fn-left','pad:fn-right','pad:mute'].includes(t.id)));
if(process.argv[2])writeFileSync(process.argv[2],JSON.stringify(outputNames.map(output=>({output,targets:padTargets(output)})),null,2));
console.log('PASS DSE default/real capability visual parity and persona target catalog');
console.log('PASS rendered DSE diagram controls, shared list targets, persona scope, bidirectional hat capabilities');`,resolveDir:process.cwd(),loader:'tsx'},bundle:true,platform:'node',format:'esm',packages:'external',loader:{'.svg':'dataurl'},alias:{'@':process.cwd()+'/src'},write:false});
await writeFile(file,"globalThis.location={search:''};\n"+result.outputFiles[0].text);
try{await import(file.href)}finally{await unlink(file)}
