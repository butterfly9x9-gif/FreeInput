import {outputName} from "./outputName";
import {useState} from 'react';
import {CaptureDialog} from './CaptureDialog';
import {keyboardLayout} from './KeyboardArt';
import {Button} from '@/components/ui/button';
import {padTargets,mouseTargets} from './capabilities';
import {entitySubgroup} from './EntityList';
// Touch contact/swipe is a held digital source; do not offer unsupported
// wheel impulses, keyboard chords or analog conversions in this editor.
export function TouchTargetPicker({kind,output,value,onSelect}:{kind:'stick'|'digital';output:string;value:string;onSelect:(v:string)=>void}) {
 const [capture,setCapture]=useState(false),[notice,setNotice]=useState('');
 const pad=padTargets(output).filter(t=>t.kind===kind);
 const keys=[...new Set([...keyboardLayout.map(k=>k.id),'Ctrl',...Array.from({length:24},(_,i)=>`F${i+1}`)])];
 const known=pad.some(t=>t.id===value)||kind==='digital'&&(value.startsWith('key:')||mouseTargets.slice(0,5).some(t=>t.id===value));
 return <div className="touch-target">输出目标<select aria-label="触摸输出目标" value={value} onChange={e=>onSelect(e.target.value)}>
 {!known&&<option value={value} disabled>请选择当前设备支持的目标</option>}
 {[...new Set(pad.map(entitySubgroup))].map(group=><optgroup key={group} label={outputName(output)+' · '+group}>{pad.filter(t=>entitySubgroup(t)===group).map(t=><option key={t.id} value={t.id}>{t.label}</option>)}</optgroup>)}
 {kind==='digital'&&<><optgroup label="鼠标">{mouseTargets.slice(0,5).map(t=><option key={t.id} value={t.id}>{t.label}</option>)}</optgroup><optgroup label="键盘">{keys.map(k=><option key={k} value={'key:'+k}>{k}</option>)}</optgroup></>}
 </select><Button variant="outline" onClick={()=>setCapture(true)}>录入映射目标</Button>{capture&&<CaptureDialog singleKeyOnly kind="target" output={output} onClose={()=>setCapture(false)} onConfirm={v=>{if(pad.some(t=>t.id===v)||kind==='digital'&&(keys.some(k=>'key:'+k===v)||mouseTargets.slice(0,5).some(t=>t.id===v))){onSelect(v);setNotice('')}else setNotice('当前行为不支持此目标，请录入'+(kind==='stick'?'摇杆':'单个按键')+'。');setCapture(false)}}/>}{notice&&<p className="hint">{notice}</p>}{kind==='stick'&&!pad.length&&<span className="hint">先在工作台选择包含摇杆的虚拟输出设备。</span>}</div>;
}
