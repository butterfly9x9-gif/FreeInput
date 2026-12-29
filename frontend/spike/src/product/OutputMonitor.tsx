import {useSyncExternalStore,type ReactNode} from 'react';
import {VisualSnapshotScope,type InputSnapshot} from './InputMonitor';
import descriptors from '../../../shared/outputDescriptors.json';
export type OutputTelemetry={fields:number[][];keys:number[];mouse:number[];motion:[number,number]};
let snapshot:InputSnapshot|null=null,previous:OutputTelemetry|undefined,persona:string|undefined;
const listeners=new Set<()=>void>();
const subscribe=(f:()=>void)=>{listeners.add(f);return()=>{listeners.delete(f)}};
const semantics:Record<string,string[]>={south:['face_a'],east:['face_b'],west:['face_x'],north:['face_y'],lb:['left_bumper'],rb:['right_bumper'],ls:['left_stick_click'],rs:['right_stick_click'],view:['view','share','back'],menu:['menu','options','start'],system:['ps','guide','home'],capture:['capture'],c:['misc1'],up:['dpad_up'],down:['dpad_down'],left:['dpad_left'],right:['dpad_right'],touch:['touchpad_click'],mute:['mute'],'fn-left':['vendor_button_occurrence_1'],'fn-right':['vendor_button_occurrence_2'],'back-left':['vendor_button_occurrence_3','paddle_p2'],'back-right':['vendor_button_occurrence_4','paddle_p1'],lt:['left_trigger_click'],rt:['right_trigger_click']};
export function presentOutput(u:OutputTelemetry,output:string):InputSnapshot {
 const catalog=(descriptors as Record<string,Record<string,number[]>>)[output]??{};
 const value=(name:string)=>{const id=catalog[name];return id?u.fields.find(f=>id.every((v,i)=>f[i]===v))?.[5]??0:0};
 const buttons=Object.entries(output==='Switch 2'?{...semantics,south:['face_b'],east:['face_a'],west:['face_y'],north:['face_x']}:semantics).filter(([,names])=>names.some(n=>value(n)!==0)).map(([id])=>'pad:'+id);
 const hat=value('dpad_hat');['up','right','down','left'].forEach((d,i)=>{if(hat&(1<<i))buttons.push('pad:'+d)});
 const named:Record<number,string>={8:'Backspace',9:'Tab',13:'Enter',16:'Shift',17:'Control',18:'Alt',27:'Escape',32:'Space',37:'ArrowLeft',38:'ArrowUp',39:'ArrowRight',40:'ArrowDown',45:'Insert',46:'Delete'};
 u.keys.forEach((down,code)=>{if(down){const key=named[code]??(code>=112&&code<=135?'F'+(code-111):String.fromCharCode(code));buttons.push('key:'+key);if(code===17)buttons.push('key:Ctrl')}});
 ['','left','right','middle','x1','x2'].forEach((key,i)=>{if(i&&u.mouse[i])buttons.push('mouse:'+key)});
 const axis=(n:string)=>Math.max(-1,Math.min(1,value(n)/(value(n)<0?32768:32767)));
 return {device:output,origin:'backend',buttons,sticks:{'pad:left-stick':[axis('left_stick_x'),-axis('left_stick_y')],'pad:right-stick':[axis('right_stick_x'),-axis('right_stick_y')]},triggers:[Math.max(0,axis('left_trigger')),Math.max(0,axis('right_trigger'))],gyro:[0,0,0]};
}
export function publishOutputSnapshot(u?:OutputTelemetry,output?:string){
 snapshot=u&&output?presentOutput(u,output):null;
 if(snapshot&&previous&&persona===output&&(u!.motion[0]!==previous.motion[0]||u!.motion[1]!==previous.motion[1]))snapshot.buttons.push('mouse:move');
 previous=u;persona=output;listeners.forEach(f=>f());
}
export function OutputSnapshotScope({output,children}:{output:string;children:ReactNode}){
 const s=useSyncExternalStore(subscribe,()=>snapshot,()=>null);
 return <VisualSnapshotScope value={s?.device===output?s:null}>{children}</VisualSnapshotScope>;
}
