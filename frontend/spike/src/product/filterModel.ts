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
export type FilterGroup={advanced:boolean;curveVersion?:number;curveFamily?:FilterFamily;level:number;custom:boolean;values:Record<string,number>};
export type FilterKind='wdp'|'combined'|'peak';
export type FilterTuningState=Record<FilterKind,FilterGroup>;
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
 return next;
}
// The compiler consumes this same versioned, production-replayed table.
export function levelValues(level:number,kind:FilterKind,family:FilterFamily='original'){return {...curves.families[family][kind][Math.max(0,Math.min(100,Math.round(level)))]};}

export function validGroup(t:FilterGroup){return !!t&&(!t.curveFamily||t.curveFamily==='original'||t.curveFamily in families)&&typeof t.advanced==='boolean'&&typeof t.custom==='boolean'&&Number.isFinite(t.level)&&t.level>=0&&t.level<=100&&!!t.values&&filterFields.every(([k,,,lo,hi])=>Number.isFinite(t.values[k])&&t.values[k]>=lo&&t.values[k]<=hi)&&t.values.mix_low<t.values.mix_high&&Math.ceil(t.values.event_window/t.values.reverse_time)+1<=512;}
export function validFilterTuning(t:FilterTuningState){return !!t&&(['wdp','combined','peak'] as const).every(k=>validGroup(t[k]));}
