import {InputReconnect} from './InputReconnect';
import {useState} from 'react';
import {devices} from './model';
import {activeLayout,changeLayout} from './controlLayouts';
import {useControlLayouts} from './useControlLayouts';
import {LayoutPicker} from './LayoutPicker';
import {LayoutControlActions,type LayoutInteraction} from './LayoutControlActions';
export function ControlLayoutSettings({device,editing,setEditing,scope,onInteraction}:{device:string;editing:boolean;setEditing:(v:boolean)=>void;scope:string;onInteraction:(v:LayoutInteraction|null)=>void}){
 useControlLayouts();const d=devices.find(v=>v.id===device),[error,setError]=useState('');
 if(!d?.controls?.length)return <div className="layout-tools"><span>控件布局</span><button onClick={()=>setEditing(!editing)}>{editing?'完成布局':'调整布局'}</button><InputReconnect/></div>;
 const p=activeLayout(d),run=(fn:()=>void)=>{try{fn();setError('')}catch(e){setError((e as Error).message)}};
 return <div className="layout-settings" onClick={e=>e.stopPropagation()}>
 <div className="layout-tools"><LayoutPicker device={d} onError={setError}/><button aria-pressed={editing} onClick={()=>setEditing(!editing)}>{editing?'完成布局':'调整布局'}</button><button onClick={()=>run(()=>{changeLayout(d,()=>{},true);setEditing(true)})}>另存布局</button><InputReconnect/></div>
 {editing&&<div className="layout-customizer"><p className="hint">右键控件或点击 ⋯，可改名、分类、合并或拆分。拖动调整位置，修改自动保存。</p><div className="layout-fields"><label>布局名称<input key={p?.id??'default'} aria-label="布局名称" defaultValue={p?.name??'我的布局'} maxLength={60} onBlur={e=>{if(e.target.value!==p?.name)run(()=>changeLayout(d,v=>{v.name=e.target.value.trim()}))}}/></label><button onClick={()=>run(()=>changeLayout(d,v=>{v.offsets={}}))}>重置位置</button></div></div>}
 <LayoutControlActions device={d} scope={scope} editing={editing} onInteraction={onInteraction} onError={setError}/>
 {error&&<p role="alert">{error}</p>}
 </div>;
}
