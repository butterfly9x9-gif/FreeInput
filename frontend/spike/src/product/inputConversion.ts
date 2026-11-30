import {resolvePair,pairMembers} from './controlLayouts';
import {devices,mappingInputControls,names,type Draft,type DeviceDefinition} from './model';
export const removeInput='__remove_input__';
type Choice={id:string;label:string;kind:string};
export type InputConversionRow={id:string;label:string;reason:string;choices:Choice[]};
export function inputConversionRows(d:Draft,next:DeviceDefinition):InputConversionRow[]{
 const old=devices.find(v=>v.id===d.device),controls=mappingInputControls(next),before=old?mappingInputControls(old):[];
 const used=new Set(Object.entries(d.buttons).filter(([,v])=>v.length).map(([k])=>k));
 for(const [k,v] of Object.entries(d.stickDirections??{}))if(v.enabled)used.add(k);
 for(const [k,v] of Object.entries(d.stickRings??{}))if(v.enabled)used.add(k);
 for(const bs of Object.values(d.buttons))for(const b of bs)if(b.type==='chord')for(const k of (b.chord??'').split(/\s*\+\s*/).filter(Boolean))used.add(k);
 const rows:InputConversionRow[]=[];
 for(const key of used){
  const kind=before.find(c=>c.id===key)?.kind??(pairMembers(key)?'stick':/^(LS|RS)$/.test(key)?'stick':/^(LS|RS)[XY]$/.test(key)?'axis':['L2','R2'].includes(key)?'trigger':'digital');
  if(controls.some(c=>c.id===key&&c.kind===kind)||resolvePair(key,next.controls??[]))continue;
  rows.push({id:'control:'+key,label:before.find(c=>c.id===key)?.label??names[key]??key,reason:'新设备没有此输入，或输入类型不同。',choices:controls.filter(c=>c.kind===kind)});
 }
 if(d.gyroEnabled&&(!next.gyro||(d.gyro.module==='quaternion'&&!d.gyro.postureMode&&next.accel===false)))rows.push({id:'gyro',label:'陀螺仪映射',reason:'新设备没有此模式所需的运动传感器。',choices:[]});
 if((d.touch||d.touchPassthrough)&&!next.touch)rows.push({id:'touch',label:'触摸板映射',reason:'新设备没有触摸板。',choices:[]});
 if(d.gyroClutch?.mode&&d.gyroClutch.mode!=='none'&&!(next.clutchControls??[]).some(c=>c.id===d.gyroClutch!.input))rows.push({id:'clutch',label:'陀螺仪启停输入',reason:'新设备没有当前启停控件。',choices:next.clutchControls??[]});
 return rows;
}
export function convertInput(source:Draft,next:DeviceDefinition,choices:Record<string,string>):Draft{
 const rows=inputConversionRows(source,next);
 for(const r of rows)if(choices[r.id]!==removeInput&&!r.choices.some(c=>c.id===choices[r.id]))throw Error('请为每个不兼容输入选择替代控件或删除映射');
 const d=structuredClone(source),resolve=(key:string)=>choices['control:'+key]??key;
 d.buttons={};d.exclusive={};d.stickDirections={};d.stickRings={};
 for(const [key,bindings] of Object.entries(source.buttons)){
  const target=resolve(key);if(target===removeInput)continue;
  const kept=structuredClone(bindings).filter(b=>{
   if(b.type!=='chord')return true;
   const members=(b.chord??'').split(/\s*\+\s*/).filter(Boolean).map(resolve);
   if(members.includes(removeInput))return false;
   if(members.includes(target)||new Set(members).size!==members.length)throw Error('组合键成员不能替换为相同按键');
   b.chord=members.join(' + ');return true;
  });
  if(kept.length)d.buttons[target]=[...(d.buttons[target]??[]),...kept];
  if(source.exclusive[key])d.exclusive[target]=true;
 }
 for(const field of ['stickDirections','stickRings'] as const)for(const [key,value] of Object.entries(source[field]??{})){
  const target=resolve(key);if(target===removeInput)continue;
  if(d[field]![target])throw Error('两个摇杆区域设置不能合并到同一控件，请分别选择');
  // The two dictionaries have distinct value types, preserved by structuredClone.
  Object.assign(d[field]!,{[target]:structuredClone(value)});
 }
 if(choices.gyro===removeInput){d.gyroEnabled=false;d.gyroConfigured=false;}
 if(choices.touch===removeInput){d.touch=false;d.touchPassthrough=false;d.touchConfigured=false;d.touchRegions=[];d.routes.touch={};}
 if(d.gyroClutch&&choices.clutch){if(choices.clutch===removeInput)d.gyroClutch.mode='none';else{d.gyroClutch.input=choices.clutch;d.gyroClutch.unipolar=next.clutchControls?.find(c=>c.id===choices.clutch)?.unipolar??false;}}
 d.device=next.id;return d;
}
