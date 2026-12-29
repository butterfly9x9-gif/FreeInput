import {createRequire,Module} from 'node:module';
import assert from 'node:assert/strict';
import path from 'node:path';
import fs from 'node:fs';
const require=createRequire(new URL('../frontend/spike/package.json',import.meta.url));
const {build}=require('esbuild');
const result=await build({stdin:{contents:`export * from './src/product/filterModel';export * from './src/product/FilterTuning';export {createElement} from 'react';export {renderToStaticMarkup} from 'react-dom/server';`,resolveDir:path.resolve('frontend/spike'),loader:'tsx'},tsconfig:'frontend/spike/tsconfig.json',bundle:true,write:false,format:'cjs',platform:'node'});
const mod=new Module(path.resolve('frontend/spike/filter-modules-test.cjs'));
mod.filename=path.resolve('frontend/spike/filter-modules-test.cjs');mod.paths=Module._nodeModulePaths(path.resolve('frontend/spike'));
mod._compile(result.outputFiles[0].text,mod.filename);
const f=mod.exports,cases=[];
for(const mode of ['Raw','WDP','Peak Stop（实验）','WDP + Peak Stop（实验）'])for(const family of ['window','joint'])for(const level of [0,3,60,100]) {
 const t=f.defaultFilterTuning(),kind=f.filterKind(mode);
 t[kind]={...t[kind],level,curveFamily:family,values:f.levelValues(level,kind,family)};
 const before=JSON.stringify(t),m=f.independentFilters(t,mode);
 assert.equal(JSON.stringify(t),before,'migration mutates legacy draft');
 assert.equal(f.independentMode(m),mode);
 assert.equal(m.shared.correction_limit,f.automaticCorrectionLimit(m));
 for(const k of ['wdp','peak'])if(m[k].version){assert.deepEqual(m[k].v1.values,t[kind].values);assert.equal(m[k].v1.level,level*.6);}
 assert.ok(f.validModules(m));
 assert.deepEqual(f.migrateFilterTuning({...t,modules:m},mode).modules,m,'saved module settings lost');
}
for(const family of ['window','joint'])for(const kind of ['wdp','peak']) {
 assert.deepEqual(f.expandedValues(60,kind,family),f.levelValues(100,kind,family),'60 must equal old 100');
 for(let i=0;i<=100;i++){const t=f.defaultFilterTuning(),m=f.independentFilters(t,'Raw');m[kind].version=1;m[kind].v1.curveFamily=family;f.setIndependentLevel(m,kind,i);assert.ok(f.validModules(m),'extended curve invalid '+i);}
}
// Every parameter exposed for the selected v1 module must continue moving.
// Check fractional edits too: a number field/slider must not become a plateau.
const linked={wdp:f.filterFields.slice(0,10).map(row=>row[0]),peak:f.filterFields.slice(10,15).map(row=>row[0])};
for(const kind of ['wdp','peak']){
 const anchor=f.expandedValues(60,kind,'joint'),end=f.expandedValues(100,kind,'joint');
 for(const key of [...linked[kind],'correction_limit']){
  const sign=Math.sign(end[key]-anchor[key]);assert.notEqual(sign,0,kind+' '+key+' freezes above 60');
  let previous=anchor[key];
  for(let i=601;i<=1000;i++){const value=f.expandedValues(i/10,kind,'joint')[key];assert.ok((value-previous)*sign>0,kind+' '+key+' plateau/reversal at '+i/10);previous=value;}
 }
 for(let n=0;n<=60;n++){
  const x=n/.6,lo=Math.floor(x),hi=Math.ceil(x),u=x-lo;
  const a=f.levelValues(lo,kind,'joint'),b=f.levelValues(hi,kind,'joint');
  const expected=Object.fromEntries(Object.keys(a).map(k=>[k,a[k]*(1-u)+b[k]*u]));
  assert.deepEqual(f.expandedValues(n,kind,'joint'),expected,'lower-range preset changed');
 }
 const saved=f.independentFilters(f.defaultFilterTuning(),'Raw');saved[kind].v1.presetRevision=2;saved[kind].v1.custom=false;
 const before=structuredClone(saved),after=f.migrateFilterModules(saved);
 assert.deepEqual(saved,before,'migration mutates input');assert.deepEqual(after[kind].v1.values,before[kind].v1.values,'custom effective values changed');
 assert.equal(after[kind].v1.custom,true);assert.equal(after[kind].v1.presetRevision,3);
 assert.deepEqual(after.wdp.v2,before.wdp.v2);assert.deepEqual(after.peak.v2,before.peak.v2);
}
// Earlier v2 test drafts retain effective speed thresholds, now independently owned.
const legacy=JSON.parse(JSON.stringify(f.independentFilters(f.defaultFilterTuning(),'Raw')));
legacy.schema=1;legacy.shared.sample_reference=720;
for(const k of ['wdp','peak'])for(const key of ['direction_threshold','sample_reference','peak_min'])delete legacy[k].v2.values[key];
const legacySnapshot=JSON.stringify(legacy),migrated=f.migrateFilterModules(legacy);
assert.equal(JSON.stringify(legacy),legacySnapshot);assert.ok(f.validModules(migrated));
assert.equal(migrated.wdp.v2.values.sample_reference,720);assert.equal(migrated.peak.v2.values.peak_min,720);
assert.equal(migrated.wdp.v2.values.direction_threshold,.7);assert.ok(!('sample_reference' in migrated.shared));
const own=f.independentFilters(f.defaultFilterTuning(),'Raw');own.wdp.version=2;own.peak.version=2;
own.wdp.v2.values.direction_threshold=.81;
f.setIndependentLevel(own,'wdp',100);const wr=own.wdp.v2.values.sample_reference;
assert.equal(own.peak.v2.values.peak_min,60);assert.equal(own.wdp.v2.values.direction_threshold,.81);
let peak=Infinity;
for(let n=0;n<=100;n++){f.setIndependentLevel(own,'peak',n);assert.ok(own.peak.v2.values.peak_min<=peak);peak=own.peak.v2.values.peak_min;assert.equal(own.wdp.v2.values.sample_reference,wr);assert.ok(f.validModules(own));}
for(const kind of ['wdp','peak']){const m=f.independentFilters(f.defaultFilterTuning(),'Raw');m[kind].version=1;m[kind].v1.curveFamily='window';f.setIndependentLevel(m,kind,60);assert.equal(m[kind].v1.curveFamily,'joint');assert.deepEqual(m[kind].v1.values,f.expandedValues(60,kind,'joint'));}
for(const w of [0,1,2])for(const p of [0,1,2]) {
 const t=f.defaultFilterTuning(),m=f.independentFilters(t,'Raw');m.wdp.version=w;m.peak.version=p;
 if(w)f.setIndependentLevel(m,'wdp',60);
 if(p)f.setIndependentLevel(m,'peak',60);
 t.modules=m;assert.ok(f.validFilterTuning(t));
 const html=f.renderToStaticMarkup(f.createElement(f.FilterTuning,{ws:{draft:{filterTuning:t,gyro:{filter:f.independentMode(m)}},edit(){}},disabled:false}));
 assert.ok(!html.includes('强度曲线')&&!html.includes('参考速度（v2 共用）'));
 assert.ok(html.includes('WDP自适应意图判断')&&html.includes('PEAKSTOP减速停枪识别'));
 assert.ok(!html.includes('v1')&&!html.includes('v2')&&!html.includes('观察窗口 N'),'retired selector rendered');
 const current=f.migrateFilterTuning(t,f.independentMode(m)).modules;
 assert.equal(current.wdp.version,w?1:0);assert.equal(current.peak.version,p?1:0);
 assert.deepEqual(current.wdp.v1.values,m.wdp.v1.values);assert.deepEqual(current.peak.v1.values,m.peak.v1.values);
 assert.deepEqual(current.wdp.v2,m.wdp.v2);assert.deepEqual(current.peak.v2,m.peak.v2);
 assert.equal(current.shared.sample_count,m.shared.sample_count);assert.equal(current.shared.correction_limit,f.automaticCorrectionLimit(current));
 assert.deepEqual(f.migrateFilterTuning({...t,modules:current},f.independentMode(current)).modules,current,'retirement must be idempotent');
 if(w===2||p===2){assert.ok(html.includes('旧版滤波已停用'));cases.push({wdp:current.wdp.version,peak:current.peak.version,modules:current});}
 assert.ok(!f.independentSummary(t,f.independentMode(m)).includes('v'));
 cases.push({wdp:current.wdp.version,peak:current.peak.version,modules:current});
}
for(const level of [70,100]){const m=f.independentFilters(f.defaultFilterTuning(),'Raw');m.wdp.version=1;m.peak.version=1;f.setIndependentLevel(m,'wdp',level);f.setIndependentLevel(m,'peak',level);cases.push({wdp:1,peak:1,modules:m});}
legacy.wdp.version=2;legacy.peak.version=2;cases.push({wdp:1,peak:1,modules:f.currentFilterModules(legacy)});
// Unequal / fractional strengths must not depend on the order of edits.
for(const levels of [[20,90],[90,20],[40,76.4],[0,100]])for(const enabled of [[1,0],[0,1],[1,1],[0,0]]){
 const make=()=>{const m=f.independentFilters(f.defaultFilterTuning(),'Raw');m.wdp.version=1;m.peak.version=1;return m};
 const a=make(),b=make();
 f.setIndependentLevel(a,'wdp',levels[0]);f.setIndependentLevel(a,'peak',levels[1]);
 f.setIndependentLevel(b,'peak',levels[1]);f.setIndependentLevel(b,'wdp',levels[0]);
 assert.equal(a.shared.correction_limit,b.shared.correction_limit,'edit order changed final cap');
 a.wdp.version=enabled[0];a.peak.version=enabled[1];f.syncCorrectionLimit(a);
 const candidates=['wdp','peak'].filter((_,i)=>enabled[i]).map((k)=>f.expandedValues(levels[k==='wdp'?0:1],k,'joint').correction_limit);
 const expected=candidates.length?Math.max(...candidates):.3;
 assert.equal(a.shared.correction_limit,expected);
 a.shared.correction_limit=.001; // stale/manual cache must not become authoritative
 assert.equal(f.currentFilterModules(a).shared.correction_limit,expected);
 cases.push({wdp:enabled[0],peak:enabled[1],expectedCorrection:expected,modules:a});
 const t=f.defaultFilterTuning();t.modules=a;
 const html=f.renderToStaticMarkup(f.createElement(f.FilterTuning,{ws:{draft:{filterTuning:t,gyro:{filter:f.independentMode(a)}},edit(){}},disabled:false}));
 assert.ok(!html.includes('总修正上限（共用）'),'manual override UI remains');
}
const invalid=structuredClone(cases.at(-1).modules);invalid.shared.sample_count=8.5;assert.equal(f.validModules(invalid),false);
const out=process.argv[2];if(out){fs.mkdirSync(path.dirname(out),{recursive:true});fs.writeFileSync(out,JSON.stringify(cases));}
console.log('Filter module migration, strength anchors, mixed versions, shared values and UI rendering passed');
