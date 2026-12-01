import {outputName} from "./outputName";
import {inputFailure} from './inputFailure';
import {useEffect,useState} from 'react';
import './session-status.css';
import {Button} from '@/components/ui/button';
import {Section} from './controls';
import {request} from '../bridge';
import {realBackend,type Session} from './realWorkspace';
import {calibrationLabel} from './GyroCalibrationStatus';
type DiagnosticSession=Session&{lastError?:string};
export function Diagnostics({ws}:{ws?:{setNotice:(text:string)=>void}}){
 const [state,setState]=useState<DiagnosticSession>(),[busy,setBusy]=useState(false),[notice,setNotice]=useState('');
 const notify=(text:string)=>ws?ws.setNotice(text):setNotice(text);
 async function refresh(){try{setState(await request<DiagnosticSession>('service.status',{logs:true}))}catch(e){notify('诊断读取失败：'+String(e))}}
 useEffect(()=>{if(realBackend)void refresh()},[]);
 const labels:Record<string,string>={idle:'未启动',preview:'输入监看',running:'映射运行中',starting:'正在启动',waiting:'初始化完成，等待有效输入',exited:'会话已结束'};
 return <Section eyebrow="SESSION" title="诊断" description="查看当前会话、输入、输出与静止校准状态。导出文件包含当前状态和最近日志，便于排查问题。">
 <div className="toolbar"><Button variant="outline" disabled={busy||!realBackend} onClick={()=>void refresh()}>刷新状态</Button><Button disabled={busy||!realBackend} onClick={async()=>{setBusy(true);try{const result=await request<{path:string}>('service.diagnostics.export',{},60000);notify('诊断文件已导出：'+result.path)}catch(e){notify('诊断导出失败：'+String(e))}finally{setBusy(false)}}}>{busy?'正在导出…':'一键导出诊断'}</Button></div>
 {!realBackend?<p>演示模式没有真实会话诊断。</p>:<dl className="diagnostic-summary"><dt>当前会话</dt><dd>{state?labels[state.state]??state.state:'正在读取…'}</dd><dt>实体输入</dt><dd>{state?.deviceKey??'尚未选择来源'} · {state?.input?'已收到输入快照':'暂无输入快照'}</dd><dt>映射输出</dt><dd>{state?.state==='running'?state.outputName?outputName(state.outputName):'等待输出状态':'当前未运行映射输出'}</dd><dt>静止校准</dt><dd>{calibrationLabel(state?.calibration)}</dd><dt>加速度计</dt><dd>{state?.accelRejected?'加速度计异常，仅可使用简单陀螺仪模式':state?.input?.accelSupported?'设备报告支持':'尚未报告可用状态'}</dd><dt>最近错误</dt><dd>{state?.lastError??(state?.exitCode?'会话异常结束，退出码 '+state.exitCode:'未记录错误')}</dd></dl>}
 {inputFailure(state?.lastError)&&<p role="status">{inputFailure(state?.lastError)}</p>}
 {state&&<details><summary>查看技术详情与最近日志</summary><pre className="probe-result" translate="no">{JSON.stringify(state,null,2)}</pre></details>}
 {!ws&&notice&&<div className="notice" role="status">{notice}<button aria-label="关闭提示" onClick={()=>setNotice('')}>×</button></div>}
 </Section>
}

