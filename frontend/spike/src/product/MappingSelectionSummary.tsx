import {resolvePair} from './controlLayouts';
import {useControlLayouts} from './useControlLayouts';
import {useInputSnapshot,controlActive} from './InputMonitor';
import {devices,names,inputControls,type Behavior} from './model';
import {labelTarget} from './capabilities';
import {relationLabel} from './relationLabel';
import type {Relation} from './RelationNavigator';
export function MappingSelectionSummary({side,input,target,device,output,relations,wide,onEdit}:{side:'input'|'output';input:string;target:string;device:string;output:string;relations:Relation[];wide:boolean;onEdit:(input:string,b:Behavior)=>void}){
 useControlLayouts();
 const live=useInputSnapshot();
 const inputName=(id:string)=>inputControls(devices.find(d=>d.id===device)!).find(c=>c.id===id)?.label??resolvePair(id,devices.find(d=>d.id===device)?.controls??[])?.label??names[id]??id;
 const label=side==='input'?inputName(input):labelTarget(target,output);
 const rows=relations.filter(r=>side==='input'?r.input===input:r.b.target===target);
 return <div className={'mapping-selection-summary '+(wide?'wide':'')}><small>{side==='input'?'当前实体输入':'当前目标输出'}</small><h2 className={side==='input'&&controlActive(live,input)?'live-input-label':''}>{label}</h2>{wide&&<div className="selection-existing"><span>已有映射 · {rows.length}</span>{rows.length?rows.map(r=><button key={r.b.id} onClick={e=>{e.stopPropagation();onEdit(r.input,r.b)}}><strong>{side==='input'?labelTarget(r.b.target,output):inputName(r.input)}</strong><small>{relationLabel(device,r.input,r.b,output)}</small></button>):null}</div>}</div>
}
