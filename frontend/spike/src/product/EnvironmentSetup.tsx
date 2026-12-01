import {useEffect,useState} from 'react';
import {request} from '../bridge';
import {Section} from './controls';
import {Button} from '@/components/ui/button';
import {outputName} from './outputName';
import {useLanguage} from './i18n';
import {environmentSummary,environmentLabels,statusTone,type EnvironmentReport,type BrowserReport,type Tone} from './environmentStatus';
import './environment-setup.css';
type Probe={state:'unverified'|'passed'|'failed';detail?:string};
type Result={cancelled?:boolean;message?:string};
export type EnvironmentApi=<T>(method:string,params?:Record<string,unknown>,timeout?:number)=>Promise<T>;
function Badge({state,label}:{state:string;label?:string}){return <span className={'environment-badge tone-'+statusTone(state)}>{label??environmentLabels[state]??state}</span>}
function Card({id,title,state,children}:{id:string;title:string;state:string;children:React.ReactNode}){return <article id={'setup-'+id} className={'environment-card tone-'+statusTone(state)}><header><h3>{title}</h3><Badge state={state}/></header>{children}</article>}
export function EnvironmentSetupPanel({notify,output='Xbox One',api=request}:{notify:(message:string)=>void;output?:string;api?:EnvironmentApi}){
 useLanguage();
 const [state,setState]=useState<EnvironmentReport|null>(null),[browser,setBrowser]=useState<BrowserReport|null>(null);
 const [busy,setBusy]=useState(false),[error,setError]=useState(''),[downloaded,setDownloaded]=useState(false),[resultText,setResultText]=useState('');
 const [probe,setProbe]=useState<Probe>({state:'unverified'});
 async function inspect(){
  const [environment,runtime,session]=await Promise.all([api<EnvironmentReport>('service.environment.check',{},55000),api<BrowserReport>('service.environment.browser',{},55000),api<{outputPreparation?:{action:string;state:string;message?:string;result?:{message?:string}}}>('service.status',{},55000)]);
  setState(environment);setBrowser(runtime);
  const last=session.outputPreparation;
  if(last?.action==='probe')setProbe({state:last.state==='completed'?'passed':'failed',detail:last.result?.message??last.message});
  else setProbe({state:'unverified'});
 }
 async function refresh(){setBusy(true);setError('');try{await inspect()}catch(e){setError(String(e))}finally{setBusy(false)}}
 useEffect(()=>{void refresh()},[]);
 async function action(method:string,message:string){setBusy(true);setError('');setResultText('');try{
  const result=await api<Result>('service.environment.'+method,{},210000);
  if(!result.cancelled){notify(message);setResultText(message);if(method==='download')setDownloaded(true)}
  await inspect();
 }catch(e){setError(String(e));if(method==='probe')setProbe({state:'failed',detail:String(e)})}finally{setBusy(false)}}
 const summary=state?environmentSummary(state,output):null;
 const locked=busy||state?.hidHide.state==='busy'||state?.recovery.state==='active';
 const outputLocked=locked||!state?.administrator||state.virtualOutput.state==='unsupported'||state.virtualOutput.restartPending;
 const bannerTone:Tone=error?'bad':summary?.tone??'neutral';
 return <div id="environment-setup"><Section eyebrow="SETUP" title="运行环境" description="按照下方提示完成准备，即可开始映射。检测不会自动安装组件或修改设备设置。">
  <div className={'environment-overview tone-'+bannerTone} role="status">
   <div><span className="environment-overline">环境状态</span><h2>{error?'环境检测需要处理':summary?.title??'正在检测运行环境…'}</h2>
   {summary&&<p>{summary.title==='需要重启电脑'?'请保存当前工作，重启电脑后重新打开 FreeInput。':summary.title==='映射会话正在使用环境'?'如需安装组件或输出自检，请先停止会话。':summary.missing.length?<><span>待完成：</span>{summary.missing.map((item,i)=><span key={item}>{i>0?' · ':''}{item}</span>)}</>:'可以继续配置和映射。输出自检可进一步确认虚拟设备能否正常创建。'}</p>}
   <p className="hint">当前输出：{outputName(output)}</p></div>
   <Button variant="outline" disabled={busy} onClick={()=>void refresh()}>{busy?'正在处理…':'重新检测'}</Button>
  </div>
  {error&&<p role="alert" className="environment-warning">{error}</p>}
  {resultText&&<p role="status">{resultText}</p>}
  {state&&<div className="environment-grid">
   <Card id="browser" title="界面运行组件" state={browser?.browser?'ready':'missing'}>
    <p>{browser?.browser?'WebView2 已就绪，无需重复安装。':'请安装 Microsoft WebView2 Evergreen Runtime，然后重新打开 FreeInput。'}</p>
    <details><summary>组件详情</summary><p className="hint">系统 WebView2：{browser?.browser??'未找到'}</p><p className="hint">.NET {browser?.dotnet} 随程序提供，无需另外安装。</p><Button variant="outline" disabled={busy} onClick={()=>void action('browser-download','已打开微软官方下载页；请选择 Evergreen Runtime。')}>微软官方下载页</Button></details>
   </Card>
   <Card id="permission" title="启动权限" state={state.administrator?'ready':'missing'}>
    <p>{state.administrator?'当前以管理员权限运行，可以准备环境和启动映射。':'请关闭程序，使用默认的 FreeInput 入口启动，并确认 Windows 管理员提示。'}</p><p className="hint">普通权限仍可编辑配置。</p>
   </Card>
   <Card id="hidhide" title="HidHide" state={state.restartPending?'restart':state.hidHide.state}>
    <p>隐藏实体手柄，避免游戏同时收到实体与虚拟手柄的输入。</p>
    {state.hidHide.state==='missing'?<p>尚未安装。先下载安装器，再打开安装。</p>:<p>{state.hidHide.detail}</p>}
    {(state.hidHide.state!=='ready'||downloaded)&&<div className="toolbar">
     <Button disabled={locked} onClick={()=>void action(downloaded?'install':'download',downloaded?'已打开安装器。完成后按提示重启 Windows，再重新检测。':'官方安装器已下载，文件校验和发布者签名均通过。')}>{downloaded?'打开安装器':'下载官方安装器'}</Button>
    </div>}
    <details><summary>已安装却未识别 / 其他选项</summary><div className="toolbar"><Button variant="outline" disabled={locked} onClick={()=>void action('select-hidhide','HidHide 已验证并绑定；后续启动会使用这个位置。')}>选择已安装的位置</Button><Button variant="outline" disabled={locked} onClick={()=>void action('reset-hidhide','已恢复自动查找。')}>自动查找</Button><Button variant="outline" disabled={busy} onClick={()=>void action('download-page','已打开官方发布页。')}>官方发布页</Button></div>{state.hidHide.path&&<p className="environment-path">{state.hidHide.path}</p>}{state.hidHide.version&&<p>版本 {state.hidHide.version}</p>}</details>
   </Card>
   <Card id="output" title="虚拟输出组件" state={!summary?.requirements.required?'ready':state.virtualOutput.state}>
    <p>{summary?.requirements.required?'用于创建游戏识别的虚拟手柄。组件随 FreeInput 提供，无需另外寻找下载。':'当前只输出键盘和鼠标，不需要虚拟手柄驱动。'}</p>
    <div className="environment-component"><span>基础输出驱动</span><Badge state={state.virtualOutput.state}/></div>
    <Button variant={['registered','newer'].includes(state.virtualOutput.state)?'outline':'default'} disabled={outputLocked} onClick={()=>void action('prepare-base','基础驱动准备完成。')}>{['registered','newer'].includes(state.virtualOutput.state)?'修复基础驱动':'安装基础驱动'}</Button>
    <div className="environment-component"><span>复合输出组件</span><Badge state={state.virtualOutput.usbip&&!['未找到','unknown'].includes(state.virtualOutput.usbip)?'registered':'missing'}/></div>
    <p className="hint">仅 Switch 2 Pro 输出需要复合组件；其他输出无需安装。</p>
    <Button variant="outline" disabled={outputLocked} onClick={()=>void action('prepare-usb','复合输出组件准备完成。')}>准备复合输出组件</Button>
    <details><summary>安装说明</summary><p>{state.virtualOutput.detail}</p><p className="hint">操作前请停止会话。安装前会请求确认；如提示重启，请重启电脑后重新检测。</p></details>
   </Card>
   <Card id="probe" title="输出自检" state={probe.state}>
    <p>检查虚拟设备能否创建、提交中立输入并正常释放。</p><p className="hint">仅验证 Xbox 360 输出路径，不代表所有输出型号或游戏都已通过测试。</p>
    <Button disabled={outputLocked||!['registered','newer','ready'].includes(state.virtualOutput.state)} onClick={()=>void action('probe','输出自检完成。')}>开始输出自检</Button>
    {!['registered','newer','ready'].includes(state.virtualOutput.state)&&<p className="hint">先安装基础输出驱动，再执行自检。</p>}
    {probe.detail&&<details><summary>查看自检结果</summary><p>{probe.detail}</p></details>}
   </Card>
   <Card id="recovery" title="异常退出恢复" state={state.recovery.state}>
    <p>{state.recovery.detail}</p>
    {state.recovery.state==='pending'&&<><p>请先停止其他会话，对照记录恢复 HidHide 设置，再核对恢复结果。</p><div className="toolbar"><Button variant="outline" disabled={busy} onClick={()=>void action('recovery-folder','已打开恢复记录所在文件夹。')}>打开恢复记录</Button><Button variant="outline" disabled={locked} onClick={()=>void action('verify-recovery','恢复状态已核对，记录已归档。')}>核对已恢复状态</Button></div></>}
   </Card>
  </div>}
 </Section></div>;
}
