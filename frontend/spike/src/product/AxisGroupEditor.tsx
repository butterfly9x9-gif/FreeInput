import {useState} from 'react';
import type {InputControl} from './inputPresentation';
import {composedId,directionLabels,isUnipolar,validateParts,type AxisPart,type AxisDirection} from './axisComposition';
import type {LayoutGroup} from './controlLayouts';
export function AxisGroupEditor({controls,name,onAdd}:{controls:InputControl[];name:string;onAdd:(g:LayoutGroup)=>void}) {
 const [parts,setParts]=useState<AxisPart[]>([{id:'',direction:'x'},{id:'',direction:'y'}]);
 let issue='';try{if(parts.some(p=>!p.id))throw Error('请选择来源轴及其负责的方向');validateParts(parts,controls);}catch(e){issue=(e as Error).message;}
 return <div className="axis-group-editor"><p className="hint">双向轴可控制整条横向或纵向；单向轴选择一个方向。相反方向同时输入时相减。</p>
 {parts.map((p,i)=><div className="layout-fields" key={i}><label>来源轴<select value={p.id} onChange={e=>setParts(parts.map((v,j)=>j!==i?v:{id:e.target.value,direction:isUnipolar(controls.find(c=>c.id===e.target.value)??{id:'',label:'',kind:''})?(['y','up','down'].includes(v.direction)?'down':'right'):v.direction}))}><option value="">请选择</option>{controls.map(c=><option key={c.id} value={c.id} disabled={parts.some((p,j)=>j!==i&&p.id===c.id)}>{c.label}</option>)}</select></label>
 <label>负责方向<select value={p.direction} onChange={e=>setParts(parts.map((v,j)=>j===i?{...v,direction:e.target.value as AxisDirection}:v))}>{Object.entries(directionLabels).filter(([key])=>!isUnipolar(controls.find(c=>c.id===p.id)??{id:'',label:'',kind:''})||!['x','y'].includes(key)).map(([key,label])=><option key={key} value={key}>{label}</option>)}</select></label>
 {parts.length>2&&<button onClick={()=>setParts(parts.filter((_,j)=>j!==i))}>移除来源</button>}</div>)}
 <div className="layout-fields"><button disabled={parts.length>=4} onClick={()=>setParts([...parts,{id:'',direction:'left'}])}>添加来源轴</button><button disabled={!!issue} onClick={()=>{onAdd({id:composedId(parts),type:'stick',label:name.trim()||'组合摇杆',members:parts.map(p=>p.id)});setParts([{id:'',direction:'x'},{id:'',direction:'y'}])}}>添加组合</button></div>
 {issue&&<p className="hint">{issue}</p>}</div>;
}
