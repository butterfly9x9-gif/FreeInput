import {createRoot} from 'react-dom/client';
import {request} from '../bridge';
import {EnvironmentSetupPanel} from './EnvironmentSetup';
import {applyTheme,type Theme} from './Theme';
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
 }finally{root.unmount();area.remove();applyTheme('dark')}
 return checks;
}
