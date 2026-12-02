import {EndpointChoice} from './EndpointChoice';
import {useState} from 'react';
import {CaptureDialog} from './CaptureDialog';
import {keyboardLayout} from './KeyboardArt';
import {Button} from '@/components/ui/button';
import {padTargets,mouseTargets} from './capabilities';
type TargetProps={kind:'stick'|'digital';output:string;value:string;onSelect:(v:string)=>void};
function touchTargets(kind:TargetProps['kind'],output:string){
 const pad=padTargets(output).filter(t=>t.kind===kind);
 const keys=[...new Set([...keyboardLayout.map(k=>k.id),'Ctrl',...Array.from({length:24},(_,i)=>`F${i+1}`)])];
 return [...pad,...(kind==='digital'?[...mouseTargets.slice(0,5),...keys.map(k=>({id:'key:'+k,label:k,kind:'digital'}))]:[])];
}
export function TouchTargetPicker({kind,output,value,onSelect}:TargetProps){
 const choices=touchTargets(kind,output);
 return <div className="touch-target"><EndpointChoice items={choices} value={value} label="触摸输出目标" onSelect={onSelect}/>
 {kind==='stick'&&!choices.length&&<span className="hint">先在工作台选择包含摇杆的虚拟输出设备。</span>}</div>;
}
// Capture shares the same allowed targets as the categorized dropdown.
export function TouchTargetCapture({kind,output,onSelect}:Omit<TargetProps,'value'>){
 const [capture,setCapture]=useState(false),[notice,setNotice]=useState('');
 return <><Button onClick={()=>setCapture(true)}>录入映射目标</Button>
 {capture&&<CaptureDialog singleKeyOnly kind="target" output={output} onClose={()=>setCapture(false)} onConfirm={v=>{
  if(touchTargets(kind,output).some(t=>t.id===v)){onSelect(v);setNotice('')}
  else setNotice('当前行为不支持此目标，请录入'+(kind==='stick'?'摇杆':'单个按键')+'。');
  setCapture(false);
 }}/>} {notice&&<p className="hint touch-capture-notice">{notice}</p>}</>;
}
