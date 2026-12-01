import {useEffect,useRef} from 'react';
import {request} from '../bridge';
import {realBackend} from './runtimeMode';
import {environmentSummary,type EnvironmentReport} from './environmentStatus';
// One read-only check per application launch. Language/page changes do not rerun it.
export function useStartupEnvironment(output:string,notify:(text:string)=>void){
 const initial=useRef({output,notify});
 initial.current={output,notify};
 useEffect(()=>{if(!realBackend)return;let active=true;
 request<EnvironmentReport>('service.environment.check',{},55000).then(report=>{
  if(!active)return;
  if(environmentSummary(report,initial.current.output).needsAttention){location.hash='diagnostics';initial.current.notify('请先完成运行环境准备；也可以返回工作台继续编辑配置。')}
 }).catch(()=>{if(active){location.hash='diagnostics';initial.current.notify('运行环境检测未完成，请在此重新检测。')}});
 return()=>{active=false};
 },[]);
}
