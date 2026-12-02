import {useEffect,useState} from 'react';
import {request} from '../bridge';
import {Section} from './controls';
type Behavior='ask'|'minimize'|'exit';
export function WindowCloseSettings(){
 const [behavior,setBehavior]=useState<Behavior>('ask'),[busy,setBusy]=useState(true),[error,setError]=useState('');
 useEffect(()=>{let active=true;const refresh=()=>{void request<{behavior:Behavior}>('service.window-close-settings').then(v=>{if(active){setBehavior(v.behavior);setError('')}}).catch(e=>{if(active)setError(String(e))}).finally(()=>{if(active)setBusy(false)})};refresh();window.addEventListener('focus',refresh);return()=>{active=false;window.removeEventListener('focus',refresh)}},[]);
 async function change(value:Behavior){setBusy(true);try{const saved=await request<{behavior:Behavior}>('service.window-close-settings',{behavior:value});setBehavior(saved.behavior);setError('')}catch(e){setError(String(e))}finally{setBusy(false)}}
 return <Section title="关闭窗口"><label>点击关闭按钮时<select aria-label="点击关闭按钮时" disabled={busy} value={behavior} onChange={e=>void change(e.target.value as Behavior)}><option value="ask">每次询问</option><option value="minimize">最小化，继续运行</option><option value="exit">退出程序</option></select></label><p className="hint">选择“每次询问”可恢复关闭提示。最小化后可从任务栏重新打开窗口。</p>{error&&<p role="alert">{error}</p>}</Section>;
}
