import {useState} from 'react';
import './session-status.css';
import {Button} from '@/components/ui/button';
export type CalibrationStatus={status:string;samples?:number;oldBiasRetained?:boolean;sourceInstance?:string};
export function calibrationLabel(c?:CalibrationStatus){const labels:Record<string,string>={NOT_REQUIRED:'穿透模式 · 不使用 FreeInput 静止校准',READY:'静止校准已完成',COLLECTING:'正在采集静止样本，请放稳手柄',RECALIBRATING:'正在重新校准，请保持静止',FAILED:'校准未完成，请放稳后重试',UNCALIBRATED:'等待静止校准',REQUESTED:'已请求校准，等待设备确认'};return c?labels[c.status]??'等待校准状态':'尚无校准记录'}
export function GyroCalibrationStatus({ws,passthrough=false}:{passthrough?:boolean;ws:{session?:{state:string;calibration?:CalibrationStatus};recalibrate:()=>Promise<unknown>}}){
 const [pending,setPending]=useState(false),c=ws.session?.calibration;
 if(passthrough||c?.status==='NOT_REQUIRED')return <div className="calibration-status"><p role="status">穿透模式 · 不使用 FreeInput 静止校准</p><p className="hint">保留设备运动数据及出厂校准，不额外扣除静止偏置。如需额外校准，请在 Steam 或游戏等接收软件中操作。</p></div>;
 return <div className="calibration-status"><p role="status">{calibrationLabel(c)}{c?.oldBiasRetained&&c.status!=='READY'?'；继续使用上次有效校准':''}</p>{ws.session?.state==='running'&&c?.status!=='READY'&&<p className="hint">未完成静止校准也可使用陀螺仪；若有漂移，请放稳手柄或点击重新静止校准。</p>}<Button variant="outline" disabled={pending||ws.session?.state!=='running'} onClick={async()=>{setPending(true);try{await ws.recalibrate()}finally{setPending(false)}}}>{pending?'正在请求…':'重新静止校准'}</Button></div>;
}
