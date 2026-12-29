import {composedValue,type ResolvedAxisPart} from './axisComposition';
// Input telemetry axes use HID screen coordinates (Y grows downward).
// Visual snapshots use Cartesian coordinates; renderers subtract Y from the SVG center.
// This adapter does not feed mapping, calibration, or device output.
export function displaySticks(axes:number[]):{LS:[number,number];RS:[number,number]} {
 return {LS:[axes[0]/32768,-axes[1]/32768],RS:[axes[2]/32768,-axes[3]/32768]};
}

export type InputControl={unipolar?:boolean;axisSources?:ResolvedAxisPart[];customLabel?:boolean;id:string;label:string;kind:string;semantic?:string;source?:string;channel?:number;channelY?:number;unipolarX?:boolean;unipolarY?:boolean;mask?:number;role?:import("./controlLayouts").ControlRole};
export type Telemetry={cadence?:import('./InputMonitor').CadenceStatus;output?:import('./OutputMonitor').OutputTelemetry;gyroSupported?:boolean;accelSupported?:boolean;accelRejected?:boolean;accelVerified?:boolean;accelIssue?:string;orientation?:[number,number,number,number];instance:number;buttons:number[];presses:number[];axes:number[];hats:number[];gyro:[number,number,number];accel:[number,number,number];touches:{active:number;x:number;y:number}[]};
// Channels come from the selected Input descriptor, never from a Sony button order.
export function presentInput(device:string,controls:InputControl[],u:Telemetry){
 const buttons:string[]=[],pressCounts:Record<string,number>={},sticks:Record<string,[number,number]>={},triggers:[number,number]=[0,0];
 const axis=(i:number|undefined)=>i===undefined?0:Math.max(-1,Math.min(1,(u.axes[i]??0)/32768));
 for(const c of controls){const i=c.channel;if(i===undefined)continue;
  if(c.source==='button'){if(u.buttons[i])buttons.push(c.id);pressCounts[c.id]=u.presses?.[i]??0;}
  else if(c.source==='hat'){if((u.hats[i]??0)&(c.mask??0))buttons.push(c.id);}
  else if(c.axisSources){const v=composedValue(c.axisSources,u.axes);sticks[c.id]=[v[0],-v[1]];}
  else if(c.kind==='stick')sticks[c.id]=[c.unipolarX?((u.axes[i]??-32768)+32768)/65535:axis(i),-(c.unipolarY?((u.axes[c.channelY!]??-32768)+32768)/65535:axis(c.channelY))];
  else if(c.kind==='trigger')triggers[c.id==='R2'?1:0]=Math.max(0,Math.min(1,((u.axes[i]??-32768)+32768)/65535));
  else if(c.source==='axis')sticks[c.id]=[axis(i),0];
 }
 return {device,cadence:u.cadence,origin:'backend' as const,buttons,pressCounts,sticks,triggers,gyro:u.gyro,accel:u.accel,accelRejected:u.accelRejected,accelVerified:u.accelVerified,accelIssue:u.accelIssue,orientation:u.orientation,touches:(u.touches??[]).flatMap((t,i)=>t.active?[{pad:'Touch',contact:i,x:t.x,y:t.y}]:[])};
}

