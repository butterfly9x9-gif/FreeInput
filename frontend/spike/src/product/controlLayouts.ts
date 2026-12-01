import type {InputControl} from './inputPresentation';

// Personal presentation metadata. HID declarations and their identities stay in Input.
export const layoutStorageKey='freeinput.control-layouts.v1';
export const layoutEvent='freeinput:control-layouts-changed';
export const roleLabels={button:'其他按键',shoulder:'肩键',trigger:'扳机',back:'背键',menu:'菜单键',face:'面键',dpad:'十字键',axis:'轴控件',extra:'额外键',stickClick:'摇杆按键'};
export type ControlRole=keyof typeof roleLabels;
export type LayoutGroup={id:string;type:'stick'|'dpad'|'face';label:string;members:string[]};
export type ControlLayoutPreset={id:string;name:string;signature:string;controls:Record<string,{label?:string;role?:ControlRole}>;groups:LayoutGroup[];offsets:Record<string,[number,number]>};
type LayoutStore={version:1;presets:ControlLayoutPreset[];selected:Record<string,string>};
type Device={id:string;family?:string;controls?:InputControl[]};
export function layoutSignature(d:Device){return JSON.stringify([d.family??'',(d.controls??[]).map(c=>[c.id,c.kind,c.source,c.semantic,c.channel,c.channelY,c.mask])]);}
export function readLayouts():LayoutStore{try{const s=JSON.parse(localStorage.getItem(layoutStorageKey)??'null');if(s?.version===1&&Array.isArray(s.presets)&&s.selected&&typeof s.selected==='object')return {...s,presets:s.presets.filter((p:ControlLayoutPreset)=>p&&typeof p.id==='string'&&typeof p.signature==='string'&&typeof p.name==='string'&&p.controls&&typeof p.controls==='object'&&Array.isArray(p.groups)&&p.offsets&&typeof p.offsets==='object')};}catch{}return {version:1,presets:[],selected:{}};}
export function compatibleLayouts(d:Device){return readLayouts().presets.filter(p=>p.signature===layoutSignature(d));}
export function activeLayout(d:Device){const s=readLayouts();const p=s.presets.find(p=>p.id===s.selected[d.id]&&p.signature===layoutSignature(d));if(p){try{validateLayout(p,d.controls??[]);return p;}catch{}}return undefined;}
function writeLayouts(s:LayoutStore){const json=JSON.stringify(s);if(json.length>350000)throw Error('布局存储已满，请删除不再使用的布局');localStorage.setItem(layoutStorageKey,json);window.dispatchEvent(new Event(layoutEvent));window.dispatchEvent(new Event('freeinput:preferences-changed'));}
export function selectLayout(d:Device,id:string){const s=readLayouts();if(id&&!s.presets.some(p=>p.id===id&&p.signature===layoutSignature(d)))throw Error('此布局与当前控件不兼容');s.selected[d.id]=id;writeLayouts(s);}
export function changeLayout(d:Device,change:(p:ControlLayoutPreset)=>void,copy=false){
 const s=readLayouts(),current=activeLayout(d);
 const p:ControlLayoutPreset=current?structuredClone(current):{id:crypto.randomUUID(),name:'我的布局',signature:layoutSignature(d),controls:{},groups:[],offsets:{}};
 if(copy){p.id=crypto.randomUUID();p.name=current?current.name+' 副本':'我的布局';}
 change(p);validateLayout(p,d.controls??[]);
 const index=s.presets.findIndex(v=>v.id===p.id);if(index<0)s.presets.push(p);else s.presets[index]=p;
 s.selected[d.id]=p.id;writeLayouts(s);
}
export function deleteLayout(d:Device){const s=readLayouts(),p=activeLayout(d);if(!p)return;s.presets=s.presets.filter(v=>v.id!==p.id);for(const id of Object.keys(s.selected))if(s.selected[id]===p.id)delete s.selected[id];writeLayouts(s);}

// A composite's identity contains its two original sources. Changing/deleting a
// visual preset can never silently redirect an existing compiled mapping.
export const pairId=(x:string,y:string)=>'Pair:'+encodeURIComponent(x)+':'+encodeURIComponent(y);
export function pairMembers(id:string):[string,string]|null{try{const parts=id.split(':');if(parts.length!==3||parts[0]!=='Pair')return null;const x=decodeURIComponent(parts[1]),y=decodeURIComponent(parts[2]);return x&&y&&x!==y?[x,y]:null;}catch{return null;}}
export function resolvePair(id:string,raw:InputControl[]):InputControl|undefined{
 const members=pairMembers(id);if(!members)return;
 const x=raw.find(c=>c.id===members[0]&&c.kind==='axis'),y=raw.find(c=>c.id===members[1]&&c.kind==='axis');
 if(x&&y)return {id,label:x.label+' / '+y.label,kind:'stick',source:'axis',channel:x.channel,channelY:y.channel};
}
export function validateLayout(p:ControlLayoutPreset,raw:InputControl[]){
 if(!p.name.trim()||p.name.length>60)throw Error('布局名称须为 1–60 个字');
 const claimed=new Set<string>(),ids=new Set<string>();
 for(const [id,c] of Object.entries(p.controls)){
  if(!raw.some(v=>v.id===id))throw Error('布局包含当前设备没有的控件');
  if(c.label!==undefined&&(!c.label.trim()||c.label.length>40))throw Error('控件名称须为 1–40 个字');
  if(c.role&&!Object.hasOwn(roleLabels,c.role))throw Error('无效的控件分类');
 }
 for(const g of p.groups){
  if(ids.has(g.id)||!g.label.trim()||g.label.length>40)throw Error('组合名称或标识无效');ids.add(g.id);
  if(!['stick','dpad','face'].includes(g.type)||g.members.length!==(g.type==='stick'?2:4))throw Error('请选齐组合的成员');
  for(const member of g.members){
   if(claimed.has(member))throw Error('同一控件不能重复加入组合，请先解除原组合');
   if(!raw.some(c=>c.id===member&&c.kind===(g.type==='stick'?'axis':'digital')))throw Error(g.type==='stick'?'摇杆需要两个不同的单轴':'按键组合需要四个不同的数字按键');
   claimed.add(member);
  }
  if(g.type==='stick'&&g.id!==pairId(g.members[0],g.members[1]))throw Error('摇杆来源与标识不符');
 }
 for(const xy of Object.values(p.offsets))if(!Array.isArray(xy)||xy.length!==2||xy.some(n=>!Number.isFinite(n)||Math.abs(n)>10000))throw Error('布局位置无效');
}
export function layoutControls(d:Device,raw:InputControl[]):InputControl[]{
 const p=activeLayout({...d,controls:raw});if(!p)return raw;
 try{validateLayout(p,raw);}catch{return raw;}
 const controls=raw.map(c=>({...c,...p.controls[c.id],customLabel:!!p.controls[c.id]?.label}));
 for(const g of p.groups){if(g.type==='stick'){const pair=resolvePair(g.id,raw);if(pair)controls.push({...pair,label:g.label,customLabel:true});}else for(const id of g.members){const c=controls.find(c=>c.id===id);if(c)c.role=g.type;}}
 return controls;
}

