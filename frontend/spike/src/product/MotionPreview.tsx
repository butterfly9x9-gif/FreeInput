import type {ReactNode} from 'react';
import {CardHeading} from './CardHeading';
import {subscribeInput,getInputSnapshot} from './InputMonitor';
import {useSyncExternalStore} from 'react';
// Body +Y up / +Z toward player -> CSS +Y down / +Z toward viewer.
export function orientationMatrix(q:number[]){
 const n=Math.hypot(...q);if(q.length!==4||!q.every(Number.isFinite)||n<1e-6)return undefined;
 const [w,x,y,z]=q.map(v=>v/n),s=[1,-1,1];
 const r=[1-2*(y*y+z*z),2*(x*y-z*w),2*(x*z+y*w),2*(x*y+z*w),1-2*(x*x+z*z),2*(y*z-x*w),2*(x*z-y*w),2*(y*z+x*w),1-2*(x*x+y*y)];
 return `matrix3d(${[0,1,2,3].flatMap(c=>[0,1,2,3].map(row=>row===3||c===3?(row===c?1:0):r[row*3+c]*s[row]*s[c])).join(',')})`;
}
export function MotionPreview({device,calibration}:{device?:string;calibration?:ReactNode}){
 const current=useSyncExternalStore(subscribeInput,getInputSnapshot),live=current&&current.device===device&&current.origin==='backend'?current:null;
 const matrix=live?.orientation?orientationMatrix(live.orientation):undefined;
 return <div className="motion-preview"><CardHeading title="空间姿态预览" action={<span className="hint">{matrix?'传感器样本融合':'等待有效姿态'}</span>}/><div className="motion-stage"><div className="motion-grid"/><div className="motion-controller" style={{transform:matrix,opacity:matrix?1:.3}}><i/><b>＋</b><span>● ●</span><em/><em/></div></div><div className="motion-values">{['X','Y','Z'].map((a,i)=><span key={a}>{a} {live?(live.gyro[i]*180/Math.PI).toFixed(2):'—'} °/s</span>)}</div><div className="motion-values">{["X","Y","Z"].map((a,i)=><span key={a}>加速度 {a} {live?.accel?live.accel[i].toFixed(3):"—"} m/s²</span>)}</div><p className="hint">逐样本角速度积分与重力校正；前端只展示姿态。优先使用设备时间，缺少时按报文到达估计。六轴无绝对航向，偏航可能漂移。</p>{calibration}</div>;
}
