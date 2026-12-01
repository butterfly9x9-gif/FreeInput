import {createRoot} from 'react-dom/client';
import {request} from '../bridge';
import {EnvironmentSetupPanel} from './EnvironmentSetup';
import {applyTheme,type Theme} from './Theme';
import {setLanguage} from './i18n';
import type {EnvironmentApi} from './EnvironmentSetup';
export async function runEnvironmentReview(){
 const checks:{name:string;pass:boolean}[]=[];
 const check=(name:string,pass:boolean)=>{checks.push({name,pass});if(!pass)throw Error(name)};
 const area=document.createElement('div');area.style.cssText='position:fixed;inset:0;z-index:9999;background:var(--background);color:var(--foreground);padding:24px;overflow:auto';document.body.append(area);
 const root=createRoot(area);const wait=()=>new Promise(r=>setTimeout(r,150));
 try{
  root.render(<EnvironmentSetupPanel notify={()=>{}}/>);
  for(let i=0;i<250&&!area.querySelector('.environment-grid')&&!area.querySelector('[role="alert"]');i++)await wait();
  check('environment service returns actual read-only result',!!area.querySelector('.environment-grid'));
  check('environment includes driver permissions and recovery',area.textContent!.includes('启动权限')&&area.textContent!.includes('虚拟输出')&&area.textContent!.includes('异常退出恢复'));
  check('environment reports shared browser and bundled managed runtime',area.textContent!.includes('界面运行组件')&&area.textContent!.includes('系统 WebView2')&&area.textContent!.includes('.NET'));
  check('installer requires explicit download before launch',!Array.from(area.querySelectorAll('button')).some(b=>b.textContent==='打开安装器'));
  for(const theme of ['dark','light','mono'] as Theme[]){
   applyTheme(theme);await wait();area.scrollTop=0;
   check(theme+' environment has no horizontal overflow',area.scrollWidth<=area.clientWidth+1);
   await request('test.capture',{name:'environment-'+theme});
  }
  const calls:string[]=[];
  let report={administrator:true,hidHide:{state:'missing',detail:''},virtualOutput:{state:'missing',detail:'',usbip:'未找到'},recovery:{state:'clear',detail:''},restartPending:false,canStartMapping:false,checkedAt:''};
  const api:EnvironmentApi=async<T,>(method:string)=>{calls.push(method);return (method==='service.environment.check'?report:method==='service.environment.browser'?{browser:'158.0',bundled:false,dotnet:'10.0'}:{}) as T};
  root.render(<EnvironmentSetupPanel key="fresh" api={api} output="Switch 2 Pro" notify={()=>{}}/>);await wait();await wait();
  check('fresh PC has clear overall setup required state',area.querySelector('.environment-overview h2')?.textContent==='还需完成环境准备');
  check('permission output and probe are separate cards',!!area.querySelector('#setup-permission')&&!!area.querySelector('#setup-output')&&!!area.querySelector('#setup-probe'));
  check('initial inspection never installs downloads or probes',calls.every(x=>['service.environment.check','service.environment.browser','service.status'].includes(x)));
  check('missing driver badges visible',area.querySelectorAll('.environment-badge.tone-warning').length>=3);
  for(const language of ['zh-CN','en'] as const){setLanguage(language);await wait();
   for(const theme of ['dark','light','mono'] as Theme[]){applyTheme(theme);await wait();area.scrollTop=0;check(language+theme+' fresh environment fits width',area.scrollWidth<=area.clientWidth+1);await request('test.capture',{name:'environment-fresh-'+language.toLowerCase()+'-'+theme})}
   if(language==='en')check('English missing prerequisites translated',!/[\u3400-\u9fff]/.test(area.querySelector('.environment-overview')!.textContent!));
  }
  setLanguage('zh-CN');await wait();
  const download=Array.from(area.querySelectorAll('button')).find(b=>b.textContent==='下载官方安装器')!;download.click();await wait();await wait();
  check('download requires separate install action',calls.includes('service.environment.download')&&!calls.includes('service.environment.install')&&Array.from(area.querySelectorAll('button')).some(b=>b.textContent==='打开安装器'));
  report={...report,hidHide:{state:'ready',detail:''},virtualOutput:{state:'registered',detail:'',usbip:'installed'},restartPending:true};
  root.render(<EnvironmentSetupPanel key="restart" api={api} notify={()=>{}}/>);await wait();await wait();
  check('restart remains prominent after install',area.querySelector('.environment-overview h2')?.textContent==='需要重启电脑');
 }finally{root.unmount();area.remove();applyTheme('dark');setLanguage('zh-CN')}
 return checks;
}
