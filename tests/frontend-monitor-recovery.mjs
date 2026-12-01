import {createRequire} from 'node:module';
import assert from 'node:assert/strict';
const require=createRequire(new URL('../frontend/spike/package.json',import.meta.url));
const {build}=require('esbuild');
const out=await build({entryPoints:['frontend/spike/src/product/monitorRecovery.ts'],bundle:true,write:false,format:'esm',platform:'node'});
const {MonitorRecovery}=await import('data:text/javascript;base64,'+Buffer.from(out.outputFiles[0].text).toString('base64'));
for(const name of ['switch2','joycon-pair','flydigi','gamesir','ps4','ps5','xbox','generic']){
 const policy=new MonitorRecovery();let now=0;
 for(let i=0;i<3;i++){
  assert(policy.shouldStart(name,{state:'idle'},now));policy.failure(now);
  for(let j=0;j<100;j++)assert(!policy.shouldStart(name,{state:'idle'},now+1));
  now+=20000;
 }
 assert(policy.blocked);assert(!policy.shouldStart(name,{state:'idle'},now));
 policy.reset();assert(policy.shouldStart(name,{state:'idle'},now));
 policy.stop();assert(!policy.shouldStart(name,{state:'exited',sessionId:'manual',exitCode:0},now+50000));
 assert(policy.shouldStart(name+'-other',{state:'idle'},now));
}
const p=new MonitorRecovery();assert(p.shouldStart('a',{state:'idle'},0));
assert(!p.shouldStart('a',{state:'exited',sessionId:'1',exitCode:0},10));
assert(p.shouldStart('a',{state:'exited',sessionId:'1',exitCode:0},3000));
assert(!p.shouldStart('a',{state:'waiting',deviceKey:'a'},5000));
p.shouldStart('a',{state:'preview',deviceKey:'a',input:{}},6000);
p.shouldStart('a',{state:'preview',deviceKey:'a',input:{}},16001);
assert.equal(p.count,0);
assert(!p.shouldStart('a',{state:'running'},90000));
 assert(!p.shouldStart('a',{state:'waiting',outputName:'Switch 2 Pro'},90001));
 assert(p.shouldStart('b',{state:'waiting',deviceKey:'a'},90002));
 assert(!p.shouldStart('b',{state:'waiting',deviceKey:'b'},90003));
console.log('MONITOR_RECOVERY_PASS: eight families, bounded failures, zero-exit backoff, manual stop, retry, valid-input stabilization, mapping isolation');
