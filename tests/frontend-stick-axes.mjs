import {spawnSync} from 'node:child_process';
import {mkdtempSync,readFileSync,rmSync} from 'node:fs';
import {tmpdir} from 'node:os';
import path from 'node:path';
import assert from 'node:assert/strict';
const dir=mkdtempSync(path.join(tmpdir(),'freeinput-axes-'));
const run=(exe,args)=>{const p=spawnSync(exe,args,{encoding:'utf8',windowsHide:true,maxBuffer:4e6});assert.equal(p.status,0,p.stderr||p.stdout||String(p.error));return p.stdout};
try{
 run('powershell.exe',['-NoProfile','-ExecutionPolicy','Bypass','-File','tests/export-axis-profiles.ps1','-Destination',dir]);
 const cases=JSON.parse(readFileSync(path.join(dir,'cases.json'),'utf8'));let checks=0;
 for(const c of cases){
  const lines=run(path.resolve(process.argv[2]),[c.file,'--axes']).trim().split(/\r?\n/);assert.equal(lines.length,9);
  for(const line of lines){
   const [seq,xx,yy,...fields]=line.split(',');const norm=v=>Number(v)/(Number(v)<0?32768:32767),x=norm(xx),y=norm(yy),v=c.component==='x'?x:y;
   const radius=c.single?Math.abs(v):Math.hypot(x,y),m=Math.max(0,Math.min(1,(radius-.1)/.8));
   const expected=radius===0?0:(c.single?Math.sign(v)*m:v/radius*m);
   assert.equal(fields.length,1,c.name+' unexpected extra/missing output at '+seq);
   const [page,usage,raw]=fields[0].split(':').map(Number);
   assert.equal(page,c.target.usage_page);assert.equal(usage,c.target.usage);
   assert(Math.abs(raw-expected*(expected<0?32768:32767))<=2,`${c.name} frame ${seq}: ${raw} vs ${expected}`);checks++;
  }
 }
 console.log(`PASS ${cases.length} UI-compiled axis mappings, ${checks} real Core output frames; X/Y cross-map, XY to scalar, axial isolation, radial processing, deadzones, release and invalid target rejection across four output families`);
}finally{rmSync(dir,{recursive:true,force:true})}
