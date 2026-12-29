import {createRequire} from 'node:module';
import assert from 'node:assert/strict';
const require=createRequire(new URL('../frontend/spike/package.json',import.meta.url));
const {build}=require('esbuild');
const built=await build({entryPoints:['frontend/spike/src/product/controlPacking.ts'],bundle:true,write:false,format:'esm',platform:'node'});
const {packControls,controlSize,avoidControlOverlap}=await import('data:text/javascript;base64,'+Buffer.from(built.outputFiles[0].text).toString('base64'));
function separated(items){for(let i=0;i<items.length;i++)for(let j=0;j<i;j++){const a=items[i],b=items[j];assert(Math.abs(a.x-b.x)>=(a.w+b.w)/2||Math.abs(a.y-b.y)>=(a.h+b.h)/2,`overlap ${a.id}/${b.id}`)}}
for(const count of [1,4,17,33,64,129]){
 const controls=Array.from({length:count},(_,i)=>({id:String(i),shape:['small','touch','stick','trigger','back',undefined][i%6]}));
 const packed=packControls(controls);
 const items=controls.map(c=>{const [x,y]=packed.get(c.id),[w,h]=controlSize(c);assert(x-w/2>=0&&x+w/2<=600);return {id:c.id,x,y,w,h}});
 separated(items);
 for(const width of [320,600,1200,1920]){const scale=width/600;separated(items.map(p=>({...p,x:p.x*scale,y:p.y*scale,w:p.w*scale,h:p.h*scale})));}
 separated(avoidControlOverlap(items.map(p=>({...p,x:150,y:80}))));
}
console.log('PASS mixed raw controls, touchpads, sticks, 1–129 fields, narrow/wide scaling, overlapping saved offsets');
