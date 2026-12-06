import {activeLayout} from './controlLayouts';
import {useControlLayouts} from './useControlLayouts';
import {realBackend} from './runtimeMode';
import {createContext,useContext,useSyncExternalStore,type ReactNode} from 'react';
import {names,inputControls,type DeviceDefinition} from './model';
export type CadenceStatus={state:'detecting'|'remembered'|'confirmed';hz?:number;reportHz?:number;timeline?:{state:'detecting'|'confirmed';hz?:number}};
export type InputSnapshot={cadence?:CadenceStatus;accelRejected?:boolean;accelVerified?:boolean;accelIssue?:string;orientation?:[number,number,number,number];device:string;buttons:string[];pressCounts?:Record<string,number>;sticks:Record<string,[number,number]>;triggers:[number,number];gyro:[number,number,number];accel?:[number,number,number];touches?:{pad:string;contact:number;x:number;y:number}[];origin:'backend'|'demo'};
let snapshot:InputSnapshot|null=null;
const listeners=new Set<()=>void>();
// Future host adapter publishes normalized source snapshots; no device I/O here.
export function publishInputSnapshot(value:InputSnapshot|null){snapshot=value;listeners.forEach(f=>f());}
export const subscribeInput=(f:()=>void)=>{listeners.add(f);return ()=>{listeners.delete(f)}};
export const getInputSnapshot=()=>snapshot;
const Context=createContext<InputSnapshot|null>(null);
export function VisualSnapshotScope({value,children}:{value:InputSnapshot|null;children:ReactNode}){return <Context.Provider value={value}>{children}</Context.Provider>}
export const useInputSnapshot=()=>useContext(Context);
export function InputSnapshotScope({device,children}:{device:string;children:ReactNode}){const s=useSyncExternalStore(subscribeInput,()=>snapshot);return <Context.Provider value={s?.device===device?s:null}>{children}</Context.Provider>}
function Value({label,value,range=1}:{label:string;value?:number;range?:number}) {
 const v=value!==undefined&&Number.isFinite(value)?value:undefined;
 return <div className="monitor-value"><span>{label}</span><output>{v===undefined?'—':v.toFixed(2)}</output><div className="monitor-track" data-empty={v===undefined}><i style={{width:v===undefined?'0%':`${Math.min(100,Math.abs(v)/range*100)}%`}}/></div></div>;
}
export function InputMonitor({device}:{device?:DeviceDefinition}){
 useControlLayouts();
 const s=useSyncExternalStore(subscribeInput,()=>snapshot),live=s?.device===device?.id?s:null;
 const generic=device?.layout==='generic'||!!device&&activeLayout(device)?.mode==='raw';
 return <section className="input-monitor"><header><div><h3>输入监看</h3><p className="hint">{live?.origin==='demo'?'演示数据 · 非真实采集':live?'实时输入':device?'等待手柄输入':'尚未连接手柄'}</p></div>{!realBackend&&<div><button disabled={!device} onClick={()=>device&&publishInputSnapshot({device:device.id,origin:'demo',buttons:[generic?'HidButton1':'Cross'],sticks:generic?{HidAxis1:[.6,.3],HidAxis2:[-.2,.5],HidAxis3:[.1,-.3]}:{LS:[.6,.3],RS:[-.2,.5]},triggers:[.35,.7],gyro:[1.2,-.8,.3],accel:[.02,9.8,.12],touches:device.touch?[{pad:generic?'HidTouch1':'Touch',contact:0,x:.35,y:.64},...(generic?[{pad:'HidTouch2',contact:0,x:.7,y:.2}]:[])]:[]})}>演示输入</button><button onClick={()=>publishInputSnapshot(null)}>清除演示</button></div>}</header>
 <div className="output-cadence"><span>输入报文频率</span><strong>{live?.cadence?.state==='detecting'?'检测中':live?.cadence?.hz?<>{Math.round(live.cadence.hz)} Hz · {live.cadence.state==='remembered'?'已记忆，核对中':'已确认'}</>:'接收输入后自动检测'}</strong></div>
 <div className="output-cadence"><span>时间线重构频率</span><strong>{live?.cadence?.timeline?.state==='confirmed'&&live.cadence.timeline.hz?<>{Math.round(live.cadence.timeline.hz)} Hz · 已确认</>:live?'检测中':'接收输入后自动检测'}</strong></div>
 <div className="monitor-grid">
 <article><h4>按键 <small>数字量</small></h4><p className="pressed-values">{live?live.buttons.map(id=>(device?inputControls(device):[]).find(c=>c.id===id)?.label??names[id]??id).join(' · ')||'无按键按下':'—'}</p>{live?.origin==='backend'&&<small>本会话已记录 {Object.values(live.pressCounts??{}).reduce((sum,n)=>sum+n,0)} 次按下 · 当前亮起表示当前按住</small>}</article>
 <article><h4>{generic?'轴控件':'摇杆'} <small>−1…1</small></h4>{generic?(device?inputControls(device):[]).filter(c=>c.kind==='axis'||c.kind==='stick').map(c=><div key={c.id}>{(c.kind==='stick'?['X','Y']:['']).map((a,j)=><Value key={a} label={c.label+(a?' '+a:'')} value={live?.sticks[c.id]?.[j]}/>)}</div>):['LS','RS'].map((id,i)=><div key={id}>{['X','Y'].map((a,j)=><Value key={a} label={`${i===0?'左':'右'} ${a}`} value={live?.sticks[id]?.[j]}/>)}</div>)}</article>
 <article><h4>扳机 <small>0…1</small></h4>{generic?<p className="hint">通用轴显示在轴控件中</p>:['左','右'].map((a,i)=><Value key={a} label={a} value={live?.triggers[i]}/>)}</article>
 <article><h4>陀螺仪 <small>°/s</small></h4>{device?.gyro?['X','Y','Z'].map((a,i)=><Value key={a} label={a} value={live?live.gyro[i]*180/Math.PI:undefined} range={10*180/Math.PI}/>):<p className="hint">未声明此能力</p>}</article>
 <article><h4>加速度计 <small>m/s²</small></h4>{device?.gyro&&device.accel!==false?['X','Y','Z'].map((a,i)=><Value key={a} label={a} value={live?.accel?.[i]} range={20}/>):<p className="hint">未声明此能力</p>}</article>
 <article><h4>触摸坐标 <small>0…1</small></h4>{!device?.touch?<p className="hint">未声明此能力</p>:live?.touches?.length?live.touches.map(t=><div className="touch-reading" key={`${t.pad}:${t.contact}`}><small>{t.pad} · 触点 {t.contact+1}</small><Value label="X" value={t.x}/><Value label="Y" value={t.y}/></div>):<p className="hint">{live?'无触点':'X —　Y —'}</p>}</article>
 </div></section>;
}

export function controlActive(s:InputSnapshot|null,id:string){
 if(!s)return false;if(s.buttons.includes(id))return true;
 if(/^(LS|RS)[XY]$/.test(id))return Math.abs(s.sticks[id.slice(0,2)]?.[id.endsWith('X')?0:1]??0)>.05;
 if(s.sticks[id]&&Math.hypot(...s.sticks[id])>.05)return true;
 const trigger=['L2','pad:lt'].includes(id)?0:['R2','pad:rt'].includes(id)?1:-1;
 return trigger===0?s.triggers[0]>.05:trigger===1?s.triggers[1]>.05:false;
}
