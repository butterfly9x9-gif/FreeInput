import expandedCurves from '../../../service/filter-strength-families-v3.json';
import curves from '../../../service/filter-strength-families-v2.json';
export type FilterFamily='original'|'window'|'joint';
export const families={window:'窗口联动',joint:'多参数联动'};
export const filterFields=[
 ['observation_window','观察窗口',20,1,100,1,'ms'],['reference_speed','参考速度',60,1,360,1,'°/s'],
 ['event_window','事件记忆窗口',190,10,1000,1,'ms'],['reverse_time','最小反向时间',3,.1,100,.1,'ms'],
 ['minimum_angle','最小有效角量',.001,.00001,1,.00001,'°'],['base_tau','主运动时间常数',25,1,200,1,'ms'],
 ['mix_low','残差混合下限',.65,.01,.99,.01,''],['mix_high','残差混合上限',.9,.02,1,.01,''],
 ['rise_tau','抑制进入时间',50,1,500,1,'ms'],['strength_limit','最大抑制强度',.25,.001,.95,.001,''],
 ['peak_tau','峰值衰减时间',40,1,500,1,'ms'],['brake_history','减速观察窗口',8,1,100,1,'ms'],
 ['confirm','停止确认时间',3,.1,100,.1,'ms'],['peak_min','最小峰值',60,1,1000,1,'°/s'],['peak_limit','停止辅助最大强度',.1,.001,.95,.001,''],
 ['correction_limit','总修正上限',.30,.001,.95,.001,''],
] as const;
export type FilterGroup={advanced:boolean;curveVersion?:number;presetRevision?:number;curveFamily?:FilterFamily;level:number;custom:boolean;values:Record<string,number>};
export type FilterKind='wdp'|'combined'|'peak';
export type FilterTuningState=Record<FilterKind,FilterGroup>&{modules?:FilterModules};
const group=():FilterGroup=>({advanced:false,curveVersion:2,curveFamily:'window',level:3,custom:false,values:{...curves.families.window.wdp[3]}});
export const defaultFilterTuning=():FilterTuningState=>({wdp:group(),combined:group(),peak:group()});
export const filterOptions=['WDP','WDP + Peak Stop','Peak Stop','无'];
export const storedModes=['WDP','WDP + Peak Stop（实验）','Peak Stop（实验）','Raw'];
export function filterKind(mode:string):FilterKind{return mode.startsWith('WDP +')?'combined':mode.startsWith('Peak')?'peak':'wdp'}
export function migrateFilterTuning(value:any,mode:string):FilterTuningState{
 const next=defaultFilterTuning();
 if(value&&'values' in value)value={...next,[filterKind(mode)]:value};
 for(const kind of ['wdp','combined','peak'] as const){
  const g=value?.[kind];if(!g)continue;
  // Preserve stored parameters. Re-labeling must not strengthen an existing Profile.
  next[kind]=g.curveVersion===2?g:{...g,curveVersion:2,level:g.level/5,custom:true,values:{...g.values,correction_limit:g.values?.correction_limit??.30}};
  if(!next[kind].curveFamily||next[kind].curveFamily==='original')next[kind]={...next[kind],curveFamily:'window',custom:true};
 }
 if(value?.modules)next.modules=currentFilterModules(value.modules);
 return next;
}
// The compiler consumes this same versioned, production-replayed table.
export function levelValues(level:number,kind:FilterKind,family:FilterFamily='original'){return {...curves.families[family][kind][Math.max(0,Math.min(100,Math.round(level)))]};}

export function validGroup(t:FilterGroup){return !!t&&(!t.curveFamily||t.curveFamily==='original'||t.curveFamily in families)&&typeof t.advanced==='boolean'&&typeof t.custom==='boolean'&&Number.isFinite(t.level)&&t.level>=0&&t.level<=100&&!!t.values&&filterFields.every(([k,,,lo,hi])=>Number.isFinite(t.values[k])&&t.values[k]>=lo&&t.values[k]<=hi)&&t.values.mix_low<t.values.mix_high&&Math.ceil(t.values.event_window/t.values.reverse_time)+1<=512;}
export function validFilterTuning(t:FilterTuningState){return !!t&&(['wdp','combined','peak'] as const).every(k=>validGroup(t[k]))&&(!t.modules||validModules(t.modules));}

// UI algorithm versions are separate from historical curve/schema versions.
export type FilterVersion=0|1|2;
export type ModuleKind='wdp'|'peak';
export type SampleGroup={advanced:boolean;level:number;custom:boolean;values:Record<string,number>};
export type FilterModule={version:FilterVersion;v1:FilterGroup;v2:SampleGroup};
export type FilterModules={schema:2;wdp:FilterModule;peak:FilterModule;retiredV2?:ModuleKind[];shared:{sample_count:number;correction_limit:number}};
export const sampleFields=[
 ['sample_reference','WDP 参考速度',60,1,2000,1,'°/s'],
 ['direction_threshold','残差分支 D 阈值',.7,.001,1,.001,''],
 ['peak_min','Peak Stop 最低峰值',60,1,2000,1,'°/s'],
 ['base_alpha','主体跟随系数 λ',.04,.001,1,.001,''],
 ['confidence_delta','置信度变化容忍度 δ',.1,.001,1,.001,''],
 ['rise_tau','抑制进入时间',50,1,500,1,'ms'],
 ['strength_limit','最大抑制强度',.99,.001,.99,.001,''],
 ['confirm','停止确认时间',3,.1,100,.1,'ms'],
] as const;
export function independentFilters(t:FilterTuningState,mode:string):FilterModules {
 if(t.modules)return currentFilterModules(t.modules);
 const kind=filterKind(mode),active=t[kind];
 const module=(name:ModuleKind):FilterModule=>{
  const source=kind==='combined'?active:t[name];
  return {version:(mode==='Raw'||mode==='Observe'||(kind!==name&&kind!=='combined'))?0:1,
   v1:{...source,presetRevision:3,values:{...source.values},level:source.level*.6,custom:true},
   v2:{advanced:false,level:3,custom:true,values:Object.fromEntries(sampleFields.map(([k,,v])=>[k,v]))}};
 };
 const result:FilterModules={schema:2,wdp:module('wdp'),peak:module('peak'),shared:{sample_count:128,correction_limit:.3}};
 syncCorrectionLimit(result);return result;
}
// Earlier test drafts stored one speed reference for both modules. Preserve its
// effective value in each new owner; only explicit slider edits retune values.
export function migrateFilterModules(value:any):FilterModules {
 if(!value||![1,2].includes(value.schema))return value;
 if(value.schema===2 && ['wdp','peak'].every(k=>value[k]?.v1?.presetRevision===3))return value;
 const m=structuredClone(value);
 if(m.schema===1){
  const reference=m.shared?.sample_reference;m.schema=2;
  for(const k of ['wdp','peak'] as const)if(m[k]?.v2?.values){
   m[k].v2.values={...Object.fromEntries(sampleFields.map(([key,,v])=>[key,v])),...m[k].v2.values};
   m[k].v2.values[k==='wdp'?'sample_reference':'peak_min']=reference;
   m[k].v2.custom=true;
  }
  if(m.shared)delete m.shared.sample_reference;
 }
 for(const k of ['wdp','peak'] as const)if(m[k]?.v1 && m[k].v1.presetRevision!==3){
  m[k].v1.custom=true;m[k].v1.presetRevision=3;
 }
 return m;
}
export function independentMode(m:FilterModules){return m.wdp.version?(m.peak.version?storedModes[1]:storedModes[0]):m.peak.version?storedModes[2]:'Raw'}
// Product policy is separate from historical schema decoding. Keep archived v2
// values and native replay support; never relabel an active v2 algorithm as v1.
export function currentFilterModules(value:FilterModules):FilterModules {
 const source=migrateFilterModules(value);
 if(!source||source.schema!==2)return source;
 const retired=(['wdp','peak'] as const).filter(k=>source[k]?.version===2);
 if(!retired.length){const m=structuredClone(source);syncCorrectionLimit(m);return m;}
 const m=structuredClone(source);
 for(const k of retired){m[k].version=1;m[k].v1.custom=true;}
 m.retiredV2=Array.from(new Set([...(m.retiredV2??[]),...retired]));
 syncCorrectionLimit(m);return m;
}
export function independentSummary(t:FilterTuningState,mode:string){
 const m=independentFilters(t,mode);
 return (['wdp','peak'] as const).filter(k=>m[k].version).map(k=>k==='wdp'?'WDP':'Peak Stop').join(' + ')||'无滤波';
}
export function expandedValues(level:number,kind:ModuleKind,family:FilterFamily='window'){
 const rows=expandedCurves.families[family==='joint'?'joint':'window'][kind];
 const i=Math.max(0,Math.min(100,level)),lo=Math.floor(i),hi=Math.ceil(i),u=i-lo;
 return Object.fromEntries(Object.keys(rows[lo]).map(k=>[k,(rows[lo] as Record<string,number>)[k]*(1-u)+(rows[hi] as Record<string,number>)[k]*u]));
}
// Derived product policy. Raw mode ignores the finite fallback required by the native schema.
export function automaticCorrectionLimit(m:FilterModules){
 const limits=(['wdp','peak'] as const).filter(k=>m[k].version!==0)
  .map(k=>expandedValues(m[k].v1.level,k,'joint').correction_limit);
 return limits.length?Math.max(...limits):.3;
}
export function syncCorrectionLimit(m:FilterModules){m.shared.correction_limit=automaticCorrectionLimit(m);}
export function setIndependentLevel(m:FilterModules,kind:ModuleKind,level:number){
 const item=m[kind],n=Math.max(0,Math.min(100,level));
 if(item.version===1){const values=expandedValues(n,kind,'joint');item.v1={...item.v1,level:n,curveVersion:3,presetRevision:3,curveFamily:'joint',custom:false,values};}
 else {
  const u=n/100;item.v2={...item.v2,level:n,custom:false,values:{...item.v2.values,
   ...(kind==='wdp'?{sample_reference:60+660*u,base_alpha:.04-.035*u,confidence_delta:.1+.2*u,rise_tau:50-49*u,strength_limit:.99}:{peak_min:60-50*u,confirm:3-2.9*u})}};
  m.shared.sample_count=Math.round(128+896*u);

 }
 syncCorrectionLimit(m);
}
export function validModules(value:FilterModules){
 const m=migrateFilterModules(value);
 if(!m||m.schema!==2||!m.shared)return false;
 const a=m.shared;if(!Number.isInteger(a.sample_count)||a.sample_count<4||a.sample_count>2048||!Number.isFinite(a.correction_limit)||a.correction_limit<=0||a.correction_limit>.99)return false;
 return (['wdp','peak'] as const).every(k=>{
  const g=m[k];if(!g||![0,1,2].includes(g.version)||!g.v1||!g.v2)return false;
  const v=g.v1.values;
  if(!v||!filterFields.every(([key,,,lo,hi])=>Number.isFinite(v[key])&&v[key]>=lo&&v[key]<=(({reference_speed:2000,base_tau:500,strength_limit:.99,peak_limit:.99,correction_limit:.99} as Record<string,number>)[key]??hi))||v.mix_low>=v.mix_high||Math.ceil(v.event_window/v.reverse_time)+1>512)return false;
  return [g.v1,g.v2].every(x=>typeof x.advanced==='boolean'&&typeof x.custom==='boolean'&&Number.isFinite(x.level)&&x.level>=0&&x.level<=100)&&sampleFields.every(([key,,,lo,hi])=>Number.isFinite(g.v2.values[key])&&g.v2.values[key]>=lo&&g.v2.values[key]<=hi);
 });
}
