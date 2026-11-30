import {useEffect,useState} from 'react';
import {request} from '../bridge';
import {realBackend} from './runtimeMode';
import {Button} from '@/components/ui/button';
import {Dialog,DialogContent,DialogHeader,DialogTitle,DialogDescription,DialogFooter} from '@/components/ui/dialog';
import {devices} from './model';
import {blankProfile} from './blankProfile';
import {convertInput,inputConversionRows,removeInput} from './inputConversion';
import type {Workspace} from './state';
export function InputConversionDialog({ws,next,onClose}:{ws:Workspace;next:string;onClose:()=>void}){
 const [choices,setChoices]=useState<Record<string,string>>({}),[error,setError]=useState('');
 const device=devices.find(d=>d.id===next)!;
 const rows=inputConversionRows(ws.draft,device),ready=ws.online.includes(next)&&(!!device.controls?.length||!('controls' in device));
 useEffect(()=>{window.dispatchEvent(new CustomEvent('mapper:inspect-input',{detail:next}));return()=>{window.dispatchEvent(new CustomEvent('mapper:inspect-input',{detail:null}));};},[next]);
 useEffect(()=>{if(!ready&&realBackend&&ws.session.state!=='running')void request('service.preview',{deviceKey:next},60000).catch(e=>setError(String(e)));},[next,ready]);
 return <Dialog open onOpenChange={v=>{if(!v)onClose()}}><DialogContent className="conversion-dialog">
 <DialogHeader><DialogTitle>更换输入 · {device.name}</DialogTitle><DialogDescription>可逐项替换或删除旧映射，也可直接新建空白配置，从头设置。已保存的原配置保留；删除组合键成员会移除使用它的组合映射。</DialogDescription></DialogHeader>
 {!ready?<p role="status">{!ws.online.includes(next)?'设备已断开，请重新连接或取消转换。':ws.session.state==='running'?'请先停止映射，再读取新设备的控件。':'正在读取新设备的控件，请保持手柄连接并开机。'}</p>:<div className="conversion-list">{rows.length?rows.map(r=><div className="conversion-row" key={r.id}><strong>{r.label}</strong><p className="hint">{r.reason}</p><label className="field"><span>转换处理</span><select aria-label={r.label+' · 转换处理'} value={choices[r.id]??''} onChange={e=>setChoices(v=>({...v,[r.id]:e.target.value}))}><option value="">请选择处理方式</option><option value={removeInput}>删除相关映射</option>{r.choices.map(c=><option key={c.id} value={c.id}>{c.label}</option>)}</select></label></div>):<p>现有映射均可用于此设备。</p>}</div>}
 {error&&<p role="alert">{error}</p>}
 <DialogFooter><Button variant="outline" onClick={onClose}>取消</Button><Button variant="outline" disabled={!ws.online.includes(next)} onClick={()=>{if(ws.replace(blankProfile(next,ws.draft.output))!==false){ws.selectDevice(next);onClose()}}}>直接新建空白配置</Button><Button disabled={!ready||rows.some(r=>!choices[r.id])} onClick={()=>{try{const draft=convertInput(ws.draft,device,choices);if(ws.replace(draft,draft.name+' · '+device.name)!==false){ws.selectDevice(next);onClose()}}catch(e){setError(String(e))}}}>生成配置副本</Button></DialogFooter>
 </DialogContent></Dialog>;
}
