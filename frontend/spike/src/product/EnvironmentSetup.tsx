import {useEffect,useState} from 'react';
import {request} from '../bridge';
import {Section} from './controls';
import {Button} from '@/components/ui/button';
import './environment-setup.css';
type Item={state:string;detail:string;path?:string;version?:string;usbip?:string;restartPending?:boolean};
type Report={canStartMapping:boolean;administrator:boolean;hidHide:Item;virtualOutput:Item;recovery:Item;restartPending:boolean;checkedAt:string};
type BrowserReport={browser:string|null;bundled:boolean;dotnet:string};
const labels:Record<string,string>={ready:'可用',missing:'未找到',error:'需要检查',inverse:'配置不兼容',busy:'会话使用中',registered:'已发现驱动包',unverified:'待验证',pending:'待核对',clear:'正常',active:'会话使用中',partial:'安装不完整',older:'需要更新',newer:'较新版本',restart:'需要重启',unsupported:'架构不支持'};
export function EnvironmentSetupPanel({notify}:{notify:(message:string)=>void}) {
 const [state,setState]=useState<Report|null>(null),[busy,setBusy]=useState(false),[error,setError]=useState(''),[downloaded,setDownloaded]=useState(false),[resultText,setResultText]=useState('');
 const [browser,setBrowser]=useState<BrowserReport|null>(null);
 async function refresh(){setBusy(true);setError('');try{const [environment,runtime]=await Promise.all([request<Report>('service.environment.check',{},55000),request<BrowserReport>('service.environment.browser',{},55000)]);setState(environment);setBrowser(runtime)}catch(e){setError(String(e))}finally{setBusy(false)}}
 useEffect(()=>{void refresh()},[]);
 async function action(method:string,message:string){setBusy(true);setError('');setResultText('');try{const result=await request<{cancelled?:boolean;archived?:boolean;message?:string}>('service.environment.'+method,{},210000);if(!result.cancelled){notify(result.message??message);if(result.message)setResultText(result.message);if(method==='download')setDownloaded(true)}setState(await request<Report>('service.environment.check',{},55000))}catch(e){setError(String(e))}finally{setBusy(false)}}
 const locked=busy||state?.hidHide.state==='busy';
 return <Section eyebrow="SETUP" title="运行环境" description="首次使用或更换电脑时，在这里检查映射所需的准备。检测只读取状态，不安装驱动或改变设备隐藏设置。">
  <div className="toolbar"><Button variant="outline" disabled={busy} onClick={()=>void refresh()}>{busy?'正在处理，请勿退出…':'重新检测'}</Button></div>
  {error&&<p role="alert" className="environment-warning">{error}</p>}
  {resultText&&<p role="status">{resultText}</p>}
  {state&&<>
   <div className="environment-grid">
    {browser&&<article><h3>界面运行组件 <small>{browser.bundled?'内置 WebView2':'共享 WebView2'}</small></h3><p>{browser.bundled?'此包携带独立浏览器运行环境。':'此包复用电脑上的 Evergreen Runtime，无需为 FreeInput 重复安装。共享组件的更新由微软管理。'}</p>{browser.browser&&<p className="hint">系统 WebView2：{browser.browser}</p>}<p className="hint">.NET {browser.dotnet} 随程序提供，无需另外安装。.NET 和输出辅助程序保留独立运行文件，不修改其他软件的环境。</p><div className="toolbar"><Button variant="outline" disabled={busy} onClick={()=>void action('browser-download','已打开微软官方下载页；请选择 Evergreen Runtime。')}>微软官方下载页</Button></div></article>}
    <article><h3>HidHide <small>{labels[state.hidHide.state]}</small></h3><p>{state.hidHide.detail}</p>{state.hidHide.version&&<p className="hint">版本 {state.hidHide.version}</p>}{state.hidHide.path&&<p className="environment-path">{state.hidHide.path}</p>}
     <div className="toolbar"><Button variant="outline" disabled={busy} onClick={()=>void action('download','官方安装器已下载，文件校验和发布者签名均通过。')}>下载官方安装器</Button>{downloaded&&<Button disabled={locked} onClick={()=>void action('install','已打开安装器。完成后按提示重启 Windows，再重新检测。')}>打开安装器</Button>}<Button variant="outline" disabled={locked} onClick={()=>void action('select-hidhide','HidHide 已验证并绑定；后续启动会使用这个位置。')}>选择已安装的位置</Button><Button variant="outline" disabled={locked} onClick={()=>void action('reset-hidhide','已恢复自动查找；若系统设置了指定位置，仍会使用该位置。')}>自动查找</Button></div>
     <p className="hint">内置下载为已核验的 Windows x64 版本 1.5.230.0。<button className="environment-help" disabled={busy} onClick={()=>void action('download-page','已打开官方发布页。')}>其他版本与官方发布说明</button></p>
    </article>
    <article><h3>启动权限 <small>{state.administrator?'管理员':'普通用户'}</small></h3><p>{state.administrator?'当前权限满足映射会话要求。':'可以编辑配置和监看输入；启动映射前请关闭程序，再使用管理员入口打开。'}</p><h3>虚拟输出 <small>{labels[state.virtualOutput.state]}</small></h3><p>{state.virtualOutput.detail}</p>{state.virtualOutput.version&&<p className="hint">已发现版本 {state.virtualOutput.version} · 随包 SDK 2.0.3</p>}<p className="hint">复合输出 USB/IP 组件：{state.virtualOutput.usbip??'尚未检查'}</p>
     <div className="toolbar"><Button variant="outline" disabled={locked||!state.administrator||state.virtualOutput.state==='unsupported'||state.virtualOutput.restartPending} onClick={()=>void action('prepare-base','基础驱动准备完成。')}>准备基础驱动</Button><Button variant="outline" disabled={locked||!state.administrator||state.virtualOutput.state==='unsupported'||state.virtualOutput.restartPending} onClick={()=>void action('prepare-usb','复合输出组件准备完成。')}>准备复合输出组件</Button><Button variant="outline" disabled={locked||!state.administrator||state.virtualOutput.state==='unsupported'||state.virtualOutput.restartPending} onClick={()=>void action('probe','输出自检完成。')}>输出自检</Button></div>
     <p className="hint">操作前请停止会话。基础部署可能建立本机受信任证书；复合组件安装可能使 USB 设备重新枚举，执行前会单独确认。自检仅验证 Xbox 360 设备创建、提交中立状态和释放，不证明游戏收到输入。</p></article>
   </div>
   {state.restartPending&&<p className="environment-warning" role="status">HidHide 有待重启的文件变更。请保存其他工作并重启 Windows，回来后重新检测。</p>}
   <article className="environment-recovery"><h3>异常退出恢复 <small>{labels[state.recovery.state]}</small></h3><p>{state.recovery.detail}</p>
    {state.recovery.state==='pending'&&<><p>停止其他 FreeInput 会话后，对照恢复记录在 HidHide 中还原本次涉及的应用、设备和隐藏开关。已有软件的其他条目应保留。下面的核对只会在原状态确认恢复后归档记录，不会替你修改驱动配置。</p><div className="toolbar"><Button variant="outline" disabled={busy} onClick={()=>void action('recovery-folder','已打开恢复记录所在文件夹。')}>打开恢复记录</Button><Button variant="outline" disabled={locked} onClick={()=>void action('verify-recovery','恢复状态已核对，记录已归档。')}>核对已恢复状态</Button></div></>}
   </article>
   <p className="hint">安装后请按安装器要求重启。若其他软件已隐藏设备，也需要检查其应用名单。<button className="environment-help" disabled={busy} onClick={()=>void action('help','已打开 HidHide 官方设置说明。')}>查看官方设置说明</button></p>
  </>}
 </Section>;
}
