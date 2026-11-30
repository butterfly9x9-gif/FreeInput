import {useEffect,useState} from 'react';
import {Minus,Square,Copy,X} from 'lucide-react';
import {request} from '../bridge';
export function WindowControls(){
 const [maximized,setMaximized]=useState(false),[error,setError]=useState('');
 const native=!!window.chrome?.webview;
 async function command(method:string){try{const state=await request<{maximized?:boolean}>(method);if(state.maximized!==undefined)setMaximized(state.maximized);setError('')}catch(e){setError(String(e))}}
 useEffect(()=>{if(!native)return;let timer:ReturnType<typeof setTimeout>;const refresh=()=>{clearTimeout(timer);timer=setTimeout(()=>void command('window.state'),80)};refresh();window.addEventListener('resize',refresh);return()=>{clearTimeout(timer);window.removeEventListener('resize',refresh)}},[native]);
 return <><div className="window-drag-region" aria-hidden="true"/><div className="window-controls" role="group" aria-label="窗口控制"><button disabled={!native} aria-label="最小化" title="最小化" onClick={()=>void command('window.minimize')}><Minus size={15}/></button><button disabled={!native} aria-label={maximized?'还原窗口':'最大化'} title={maximized?'还原窗口':'最大化'} onClick={()=>void command('window.toggleMaximize')}>{maximized?<Copy size={13}/>:<Square size={13}/>}</button><button disabled={!native} className="window-close" aria-label="关闭程序" title="关闭" onClick={()=>void command('window.close')}><X size={17}/></button></div>{error&&<div className="window-command-error" role="alert">{error}</div>}</>;
}
