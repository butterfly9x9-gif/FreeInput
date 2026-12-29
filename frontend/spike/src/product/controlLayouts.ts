import {composedParts,composedId,isBipolarComposition,validateParts,isUnipolar} from './axisComposition';
import type {InputControl} from './inputPresentation';
import type {Draft} from './model';

// Personal presentation metadata. HID declarations and their identities stay in Input.
export const layoutStorageKey='freeinput.control-layouts.v1';
export const layoutEvent='freeinput:control-layouts-changed';
export const roleLabels={button:'其他按键',shoulder:'肩键',trigger:'扳机',back:'背键',menu:'菜单键',face:'面键',dpad:'十字键',axis:'轴控件',extra:'额外键',stickClick:'摇杆按键'};
export type ControlRole=keyof typeof roleLabels;
export type LayoutGroup={id:string;type:'stick'|'bipolar'|'dpad'|'face';label:string;members:string[]};
export type ControlLayoutPreset={mode?:'raw';id:string;name:string;signature:string;controls:Record<string,{label?:string;role?:ControlRole}>;groups:LayoutGroup[];offsets:Record<string,[number,number]>};
type LayoutStore={version:1;presets:ControlLayoutPreset[];selected:Record<string,string>};
type Device={id:string;family?:string;controls?:InputControl[]};
// Names/presentation semantics are not control identity. Keep the v1 storage
// envelope readable while versioning the signature independently.
export function layoutSignature(d:Device){return JSON.stringify({version:2,family:d.family??'',controls:(d.controls??[]).map(c=>[c.id,c.kind,c.source,c.channel,c.channelY,c.mask])});}
export function layoutSignatureMatches(signature:string,d:Device){
 if(signature===layoutSignature(d))return true;
 try{
  const old=JSON.parse(signature);
  if(!Array.isArray(old)||old.length!==2||typeof old[0]!=='string'||!Array.isArray(old[1])||old[1].some((r:unknown)=>!Array.isArray(r)||r.length!==7))return false;
  return JSON.stringify({version:2,family:old[0],controls:old[1].map((r:unknown[])=>[r[0],r[1],r[2],r[4],r[5],r[6]])})===layoutSignature(d);
 }catch{return false;}
}
export function readLayouts():LayoutStore{try{const s=JSON.parse(localStorage.getItem(layoutStorageKey)??'null');if(s?.version===1&&Array.isArray(s.presets)&&s.selected&&typeof s.selected==='object')return {...s,presets:s.presets.filter((p:ControlLayoutPreset)=>p&&typeof p.id==='string'&&typeof p.signature==='string'&&typeof p.name==='string'&&p.controls&&typeof p.controls==='object'&&Array.isArray(p.groups)&&p.offsets&&typeof p.offsets==='object')};}catch{}return {version:1,presets:[],selected:{}};}
export function compatibleLayouts(d:Device){return [rawLayout(d),...builtinLayouts(d),...readLayouts().presets.flatMap(p=>{const migrated=migrateLayout(p,d);return migrated?[migrated]:[];})];}
export function activeLayout(d:Device){const s=readLayouts();const p=compatibleLayouts(d).find(p=>p.id===s.selected[d.id]);if(p){try{validateLayout(p,p.mode==='raw'?rawHidControls(d.controls??[]):d.controls??[]);return p;}catch{}}return undefined;}
function writeLayouts(s:LayoutStore){const json=JSON.stringify(s);if(json.length>350000)throw Error('布局存储已满，请删除不再使用的布局');localStorage.setItem(layoutStorageKey,json);window.dispatchEvent(new Event(layoutEvent));window.dispatchEvent(new Event('freeinput:preferences-changed'));}
export function selectLayout(d:Device,id:string){const s=readLayouts();if(id&&!compatibleLayouts(d).some(p=>p.id===id))throw Error('此布局与当前控件不兼容');s.selected[d.id]=id;writeLayouts(s);}
export function changeLayout(d:Device,change:(p:ControlLayoutPreset)=>void,copy=false){
 const s=readLayouts(),current=activeLayout(d);
 const p:ControlLayoutPreset=current?structuredClone(current):{id:crypto.randomUUID(),name:'我的布局',signature:layoutSignature(d),controls:{},groups:[],offsets:{}};
 if(copy||p.id.startsWith('builtin:')){p.id=crypto.randomUUID();p.name=current?current.name+' 副本':'我的布局';}
 p.signature=layoutSignature(d);
 change(p);validateLayout(p,p.mode==='raw'?rawHidControls(d.controls??[]):d.controls??[]);
 const index=s.presets.findIndex(v=>v.id===p.id);if(index<0)s.presets.push(p);else s.presets[index]=p;
 s.selected[d.id]=p.id;writeLayouts(s);
}
export function deleteLayout(d:Device,presetId?:string){const s=readLayouts(),p=presetId?compatibleLayouts(d).find(v=>v.id===presetId):activeLayout(d);if(!p||p.id.startsWith('builtin:'))return;s.presets=s.presets.filter(v=>v.id!==p.id);for(const id of Object.keys(s.selected))if(s.selected[id]===p.id)delete s.selected[id];writeLayouts(s);}

// A composite's identity contains its two original sources. Changing/deleting a
// visual preset can never silently redirect an existing compiled mapping.
export const pairId=(x:string,y:string)=>'Pair:'+encodeURIComponent(x)+':'+encodeURIComponent(y);
export function pairMembers(id:string):string[]|null{const composed=composedParts(id);if(composed)return composed.map(p=>p.id);try{const parts=id.split(':');if(parts.length!==3||parts[0]!=='Pair')return null;const x=decodeURIComponent(parts[1]),y=decodeURIComponent(parts[2]);return x&&y&&x!==y?[x,y]:null;}catch{return null;}}
export function resolvePair(id:string,raw:InputControl[]):InputControl|undefined{
 const parts=composedParts(id);
 if(parts){raw=rawHidControls(raw);try{validateParts(parts,raw);}catch{return;}
 const sources=parts.map(p=>({...p,channel:raw.find(c=>c.id===p.id)!.channel!,unipolar:isUnipolar(raw.find(c=>c.id===p.id)!)}));
 return {id,label:parts.map(p=>raw.find(c=>c.id===p.id)!.label).join(' / '),kind:isBipolarComposition(id)?'axis':'stick',unipolar:false,source:'axis',channel:sources[0].channel,channelY:sources[1].channel,axisSources:sources};}
 const members=pairMembers(id);if(!members)return;
 raw=rawHidControls(raw);
 const x=raw.find(c=>c.id===members[0]&&c.kind==='axis'),y=raw.find(c=>c.id===members[1]&&c.kind==='axis');
 if(x&&y)return {id,label:x.label+' / '+y.label,kind:'stick',source:'axis',channel:x.channel,channelY:y.channel,unipolarX:isUnipolar(x),unipolarY:isUnipolar(y)};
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
  if(!['stick','bipolar','dpad','face'].includes(g.type)||((g.type==='stick'||g.type==='bipolar')?!pairMembers(g.id)||g.members.length!==pairMembers(g.id)!.length:g.members.length!==4))throw Error('请选齐组合的成员');
  for(const member of g.members){
   if(claimed.has(member))throw Error('同一控件不能重复加入组合，请先解除原组合');
   if(!raw.some(c=>c.id===member&&((g.type==='stick'||g.type==='bipolar')?c.source==='axis'&&c.kind!=='stick':c.kind==='digital')))throw Error((g.type==='stick'||g.type==='bipolar')?'摇杆需要两个不同的单轴':'按键组合需要四个不同的数字按键');
   claimed.add(member);
  }
  if((g.type==='stick'||g.type==='bipolar')){if((g.type==='bipolar')!==isBipolarComposition(g.id))throw Error('组合类型与标识不符');const parts=composedParts(g.id);if(parts){validateParts(parts,rawHidControls(raw));if(JSON.stringify(g.members)!==JSON.stringify(parts.map(p=>p.id)))throw Error('摇杆来源与标识不符');}else if(g.id!==pairId(g.members[0],g.members[1]))throw Error('摇杆来源与标识不符');}
 }
 for(const xy of Object.values(p.offsets))if(!Array.isArray(xy)||xy.length!==2||xy.some(n=>!Number.isFinite(n)||Math.abs(n)>10000))throw Error('布局位置无效');
}
export function layoutControls(d:Device,raw:InputControl[]):InputControl[]{
 const p=activeLayout({...d,controls:raw});if(!p)return raw;
 if(p.mode==='raw')raw=rawHidControls(raw);
 try{validateLayout(p,raw);}catch{return raw;}
 const controls=raw.map(c=>({...c,...p.controls[c.id],customLabel:!!p.controls[c.id]?.label}));
 for(const g of p.groups){if((g.type==='stick'||g.type==='bipolar')){const pair=resolvePair(g.id,raw);if(pair)controls.push({...pair,label:g.label,customLabel:true});}else for(const id of g.members){const c=controls.find(c=>c.id===id);if(c)c.role=g.type;}}
 return controls;
}

// A host-side optional presentation preset, never an inferred receiver model.
// Selecting it changes labels/groups only; default remains raw HID controls.
function legacyFlydigi(d:Device){return d.id.includes('|flydigi-hid|')&&
 Array.from({length:23},(_,i)=>'button_'+(i+1)).every(id=>d.controls?.some(c=>c.id===id&&c.kind==='digital'))&&
 Array.from({length:6},(_,i)=>'axis_'+(i+1)).every(id=>d.controls?.some(c=>c.id===id&&c.kind==='axis'));}
function builtinLayouts(d:Device):ControlLayoutPreset[]{
 if(!legacyFlydigi(d))return [];
 const labels=['A','B','X','Y','LB','RB','Back','Start','L3','R3','Home','M1','M2','M3','M4','C','Z','M5','M6','Pair','Return','LT','RT'];
 const controls:ControlLayoutPreset['controls']={};
 labels.forEach((label,i)=>{controls['button_'+(i+1)]={label,role:i<4?'face':i<6?'shoulder':i===8||i===9?'stickClick':i>=11&&i<=18?'extra':i>=21?'trigger':'menu'};});
 controls.axis_5={label:'Wheel X',role:'axis'};controls.axis_6={label:'Wheel Y',role:'axis'};
 return [{id:'builtin:flydigi-apex2',name:'八爪鱼 2 / Apex 2',signature:layoutSignature(d),controls,offsets:{},groups:[
  {id:pairId('axis_1','axis_2'),type:'stick',label:'L',members:['axis_1','axis_2']},
  {id:pairId('axis_3','axis_4'),type:'stick',label:'R',members:['axis_3','axis_4']},
  {id:'face',type:'face',label:'ABXY',members:['button_4','button_2','button_1','button_3']},
  ...(['Up','Right','Down','Left'].every(id=>d.controls?.some(c=>c.id===id))?[{id:'dpad',type:'dpad' as const,label:'D-pad',members:['Up','Right','Down','Left']}]:[])
 ]}];
}

// Compatibility for former presentation IDs on the same 23-channel wire layout.
// No device guessing: migration requires the same selected physical identity and
// every expected raw channel. A different device still uses the conversion UI.
export function migrateLegacyInputDraft(source:Draft,device:Device):Draft{
 if(source.device!==device.id||!device.id.includes('|flydigi-hid|'))return source;
 const aliases:Record<string,string>=legacyFlydigi(device)?{Cross:'button_1',Circle:'button_2',Square:'button_3',Triangle:'button_4',L1:'button_5',R1:'button_6',back:'button_7',start:'button_8',L3:'button_9',R3:'button_10',Guide:'button_11',C:'button_16',Z:'button_17',M5:'button_18',M6:'button_19',pair:'button_20',return:'button_21',LT_digital:'button_22',RT_digital:'button_23',wheel_x:'axis_5',wheel_y:'axis_6',LS:pairId('axis_1','axis_2'),RS:pairId('axis_3','axis_4'),LSX:'axis_1',LSY:'axis_2',RSX:'axis_3',RSY:'axis_4'}:
 {C:'button_16',Z:'button_17',LM:device.controls?.some(c=>c.id==='button_20')?'button_18':'button_16',RM:device.controls?.some(c=>c.id==='button_20')?'button_19':'button_17',circle_button:'button_20'};
 if(legacyFlydigi(device))for(let i=1;i<=4;i++)aliases['M'+i]='button_'+(i+11);
 for(const [old,next] of Object.entries(aliases))if(device.controls?.some(c=>c.id===old)||!device.controls?.some(c=>c.id===next)&&!resolvePair(next,device.controls??[]))delete aliases[old];
 const resolve=(id:string):string=>{const parts=composedParts(id);if(parts)return composedId(parts.map(p=>({...p,id:resolve(p.id)})),isBipolarComposition(id)?'bipolar':'stick');const pair=pairMembers(id);return pair?pairId(resolve(pair[0]),resolve(pair[1])):aliases[id]??id;};
 const d=structuredClone(source);d.buttons={};
 if(d.gyroClutch)d.gyroClutch.input=resolve(d.gyroClutch.input);
 for(const [id,rows] of Object.entries(source.buttons)){
  const mapped=resolve(id);d.buttons[mapped]=[...(d.buttons[mapped]??[]),...structuredClone(rows).map(b=>({...b,...(b.chord?{chord:b.chord.split(/\s*\+\s*/).map(resolve).join(' + ')}:{})}))];
 }
 for(const key of ['exclusive','stickDirections','stickRings'] as const){
  const values=source[key];if(values)Object.assign(d,{[key]:Object.fromEntries(Object.entries(values).map(([id,value])=>[resolve(id),value]))});
 }
 return JSON.stringify(d)===JSON.stringify(source)?source:d;
}

function migrateLayout(p:ControlLayoutPreset,d:Device):ControlLayoutPreset|undefined{
 if(layoutSignatureMatches(p.signature,d))return p;
 try{
  const parsed=JSON.parse(p.signature),family=Array.isArray(parsed)?parsed[0]:parsed.family;
  const rows:unknown[][]=Array.isArray(parsed)?parsed[1].map((r:unknown[])=>[r[0],r[1],r[2],r[4],r[5],r[6]]):parsed.version===2?parsed.controls:[];
  if(family!==(d.family??'')||!rows.length)return;
  const aliases:Record<string,string>={},added:LayoutGroup[]=[],raw=d.controls??[];
  for(const r of rows){
   const [id,kind,source,channel,channelY,mask]=r;
   const matches=raw.filter(c=>c.kind===kind&&c.source===source&&c.channel===channel&&(c.channelY??null)===(channelY??null)&&(c.mask??null)===(mask??null));
   if(matches.length===1){aliases[String(id)]=matches[0].id;continue;}
   if(kind==='stick'&&source==='axis'){
    const x=raw.filter(c=>c.kind==='axis'&&c.source==='axis'&&c.channel===channel),y=raw.filter(c=>c.kind==='axis'&&c.source==='axis'&&c.channel===channelY);
    if(x.length===1&&y.length===1){const pair=pairId(x[0].id,y[0].id);aliases[String(id)]=pair;added.push({id:pair,type:'stick',label:p.controls[String(id)]?.label??String(id),members:[x[0].id,y[0].id]});continue;}
   }
   return;
  }
  const resolve=(id:string):string=>{const parts=composedParts(id);if(parts)return composedId(parts.map(p=>({...p,id:resolve(p.id)})),isBipolarComposition(id)?'bipolar':'stick');const pair=pairMembers(id);return pair?pairId(resolve(pair[0]),resolve(pair[1])):aliases[id]??id;};
  const next=structuredClone(p);next.signature=layoutSignature(d);
  next.controls=Object.fromEntries(Object.entries(p.controls).flatMap(([id,value])=>raw.some(c=>c.id===resolve(id))?[[resolve(id),value]]:[]));
  next.groups=p.groups.map(g=>({...g,id:resolve(g.id),members:g.members.map(resolve)}));
  next.groups.push(...added.filter(g=>!next.groups.some(existing=>existing.id===g.id)));
  next.offsets=Object.fromEntries(Object.entries(p.offsets).map(([id,value])=>[resolve(id),value]));
  validateLayout(next,raw);return next;
 }catch{return;}
}


// Presentation only: preserve compiler IDs and source channels when ungrouping.
export function rawHidControls(controls:InputControl[]):InputControl[]{
 return controls.flatMap<InputControl>(c=>c.kind==='stick'&&c.source==='axis'&&c.channelY!==undefined
  ?[{...c,id:c.id+'X',kind:'axis',channelY:undefined},{...c,id:c.id+'Y',kind:'axis',channel:c.channelY,channelY:undefined}]:[{...c,unipolar:isUnipolar(c),kind:c.source==='axis'?'axis':c.kind}])
 .map((c,i)=>({...c,customLabel:false,role:c.source==='axis'?'axis':'button',label:(c.source==='axis'?'轴 ':c.source==='hat'?'方向帽 ':'按键 ')+((c.channel??i)+1)+(c.source==='hat'?' · '+({1:'↑',2:'→',4:'↓',8:'←'}[c.mask??0]??''):'')}));
}
function rawLayout(d:Device):ControlLayoutPreset{return {id:'builtin:raw-hid',name:'原始 HID 布局',mode:'raw',signature:layoutSignature(d),controls:{},groups:[],offsets:{}};}
export function layoutBaseControls(d:Device){return activeLayout(d)?.mode==='raw'?rawHidControls(d.controls??[]):d.controls??[];}
