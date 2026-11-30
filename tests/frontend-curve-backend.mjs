import {createRequire} from 'node:module';
import {Module} from 'node:module';
import {spawnSync} from 'node:child_process';
import {mkdtempSync,readFileSync,rmSync} from 'node:fs';
import {tmpdir} from 'node:os';
import path from 'node:path';
import assert from 'node:assert/strict';
const require=createRequire(new URL('../frontend/spike/package.json',import.meta.url));
const {build}=require('esbuild');
const bundled=await build({stdin:{contents:"export {responseAt} from './responseCurve';export {accelerationResponse} from './accelerationCurve';",resolveDir:path.resolve('frontend/spike/src/product')},bundle:true,write:false,format:'cjs',platform:'node'});
const mod=new Module('curve-preview');mod._compile(bundled.outputFiles[0].text,'curve-preview');
const {responseAt,accelerationResponse}=mod.exports;
const probe=path.resolve(process.argv[2]);
const dir=mkdtempSync(path.join(tmpdir(),'freeinput-curves-'));
const run=(exe,args)=>{const p=spawnSync(exe,args,{encoding:'utf8',windowsHide:true,maxBuffer:4e6});assert.equal(p.status,0,p.stderr||p.stdout||String(p.error));return p.stdout};
try{
 run('powershell.exe',['-NoProfile','-ExecutionPolicy','Bypass','-File','tests/export-curve-profiles.ps1','-Destination',dir]);
 const cases=JSON.parse(readFileSync(path.join(dir,'cases.json'),'utf8'));
 let comparisons=0,maxError=0;const midpoints={};
 for(const c of cases){
  const lines=run(probe,[c.file]).trim().split(/\r?\n/);
  assert(lines.length>=401,c.name+' missing native samples');
  for(const line of lines){const [kind,xx,yy,oo]=line.split(','),x=Number(xx),y=Number(yy),output=Number(oo);
   assert.equal(kind,c.kind);const expected=kind==='gyro'?1+2*accelerationResponse(c.aim,x):responseAt(c.points,x);
   for(const [actual,wanted] of [[y,expected],[output,kind==='stick'&&x===0?0:expected]]){
    const error=Math.abs(actual-wanted);assert(error<1e-10,`${c.name} at ${x}: native=${actual}, UI=${wanted}`);maxError=Math.max(maxError,error);comparisons++;
   }
   if(x===.2)midpoints[c.name]=output;
  }
 }
 for(const c of cases.filter(c=>c.mode==='straight')){
  const base=c.name.slice(0,-8);const values=['straight','bent','smooth','moved'].map(m=>midpoints[base+m]);
  assert(new Set(values.map(v=>v.toFixed(8))).size===4,c.name+' edits must change native processing output');
 }
 console.log(`PASS ${cases.length} compiled profiles, ${comparisons} UI/native output comparisons, max error ${maxError}; stick/mouse and simple/quaternion mouse/stick/IMU routes; straight, bent, smooth junction, S-curve plateau joins, moved node`);
 console.log(JSON.stringify(midpoints,null,2));
}finally{rmSync(dir,{recursive:true,force:true})}
