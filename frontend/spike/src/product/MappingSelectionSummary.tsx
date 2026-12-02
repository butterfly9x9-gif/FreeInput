import {CardHeading} from './CardHeading';
import {groupRelations} from './relationGroups';
import {resolvePair} from './controlLayouts';
import {useControlLayouts} from './useControlLayouts';
import {useInputSnapshot,controlActive} from './InputMonitor';
import {devices,names,inputControls,type Behavior} from './model';
import {labelTarget} from './capabilities';
import {relationLabel} from './relationLabel';
import type {Relation} from './RelationNavigator';
export function MappingSelectionSummary({side,input,target,device,output,relations,regionNames={},wide,onEdit}:{side:'input'|'output';input:string;target:string;device:string;output:string;relations:Relation[];regionNames?:Record<string,string>;wide:boolean;onEdit:(input:string,b:Behavior)=>void}){
 useControlLayouts();
 const live=useInputSnapshot();
 const inputName=(id:string)=>inputControls(devices.find(d=>d.id===device)!).find(c=>c.id===id)?.label??resolvePair(id,devices.find(d=>d.id===device)?.controls??[])?.label??names[id]??id;
 const label=side==='input'?inputName(input):labelTarget(target,output);
 const rows=relations.filter(r=>side==='input'?r.input===input:r.b.target===target);
 return <div className={'mapping-selection-summary '+(wide?'wide':'')}><CardHeading title={side==='input'?'当前实体输入':'当前目标输出'} value={<span className={side==='input'&&controlActive(live,input)?'live-input-label':''}>{label}</span>}/>{wide&&<div className="selection-existing"><span>已有映射 · {rows.length}</span>{groupRelations(rows,side==='output').map(card=><button key={card.key} onClick={e=>{e.stopPropagation();onEdit(card.rows[0].input,card.rows[0].b)}}><strong>{side==='input'?[...new Set(card.rows.map(r=>labelTarget(r.b.target,output)))].join(' · '):inputName(card.rows[0].input)}</strong><small>{card.region?regionNames[card.key]??'方向区域':relationLabel(device,card.rows[0].input,card.rows[0].b,output)}</small></button>)}</div>}</div>
}
