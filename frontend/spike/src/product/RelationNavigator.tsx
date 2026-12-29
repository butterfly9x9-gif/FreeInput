import {RelationPager} from './RelationPager';
import {CardHeading} from './CardHeading';
import {groupRelations} from './relationGroups';
import {EndpointChoice} from './EndpointChoice';
import {entitySubgroup,type Entity} from './EntityList';
import {useControlLayouts} from './useControlLayouts';
import {resolvePair} from './controlLayouts';
import {useInputSnapshot,controlActive} from './InputMonitor';
import {CameraIcon} from './CameraIcon';
import {relationLabel} from './relationLabel';
import {Popover} from 'radix-ui';
import {keyboardLayout} from './KeyboardArt';
import {useState,useEffect} from 'react';
import {mappingInputControls,devices,names,type Behavior} from './model';
import {cameraTargets,mappingPadTargets,mouseTargets,labelTarget} from './capabilities';
export type Relation={input:string;b:Behavior};
export function RelationNavigator({requestPick=false,side,input,target,output,device,relations,activeId,regionNames={},onSelect,onEdit,onRemove,onReplace}:{requestPick?:boolean;device:string;side:'input'|'output';input:string;target:string;output:string;relations:Relation[];activeId?:string;regionNames?:Record<string,string>;onSelect:(id:string)=>void;onEdit:(r:Relation)=>void;onRemove:(r:Relation)=>void;onReplace:(r:Relation,id:string)=>void}){
 useControlLayouts(); const live=useInputSnapshot();
 const group=(c:Entity)=>cameraTargets.some(t=>t.id===c.id)?'视角':c.id.startsWith('key:')?'按键 · 键盘':c.id.startsWith('mouse:')?'鼠标':(['stick','axis','trigger'].includes(c.kind)?'轴':'按键')+' · '+entitySubgroup(c);
 const inputs=mappingInputControls(devices.find(d=>d.id===device)!).filter(c=>c.id!=='Touch');
 const outputs=[...mappingPadTargets(output),...mouseTargets,...cameraTargets,...new Map(keyboardLayout.map(k=>[k.id,{id:'key:'+k.id,label:k.label,kind:'digital'}])).values()];
 const anchorItem=(side==='input'?outputs:inputs).find(c=>c.id===(side==='input'?target:input));
 const priority=anchorItem?group(anchorItem):'';
 const choices=side==='input'?inputs:outputs;
 const score=(g:string)=>g===priority?2:g.split(' · ')[0]===priority.split(' · ')[0]?1:0;
 const groups=[...new Set(choices.map(c=>group(c)))].sort((a,b)=>score(b)-score(a));
 const [pickerOpen,setPickerOpen]=useState(false);
 useEffect(()=>{setPickerOpen(requestPick)},[requestPick]);
 const isInput=side==='input',selected=isInput?input:target,anchor=isInput?target:input;
 const inputName=(id:string)=>inputs.find(c=>c.id===id)?.label??resolvePair(id,devices.find(d=>d.id===device)?.controls??[])?.label??names[id]??id;
 const label=(id:string)=>isInput?inputName(id):id?labelTarget(id,output):'未映射';
 const related=relations.filter(r=>isInput?r.b.target===target:r.input===input);
 const [detailsOpen,setDetailsOpen]=useState(true);
 const details=selected?relations.filter(r=>isInput?r.input===selected:r.b.target===selected):[];

 const mode=(r:Relation)=>relationLabel(device,r.input,r.b,output);
 const remove=(r:Relation)=><button className="remove-relation" aria-label={`删除 ${inputName(r.input)} ${mode(r)} → ${labelTarget(r.b.target,output)}`} onClick={e=>{e.stopPropagation();onRemove(r)}}>×</button>;
 return <div className="relation-navigator" onClick={e=>{if((e.target as Element).closest("button,summary,input,select"))e.stopPropagation()}} onKeyDown={e=>{if((e.target as Element).closest("button,summary,input,select"))e.stopPropagation()}}>
  <CardHeading title={isInput?'实体输入':'目标输出'} value={anchor?(isInput?`实体输入 → ${labelTarget(target,output)}`:`${inputName(input)} → 输出目标`):(!input&&!target?'未选择任何实体输入或虚拟输出':isInput?'请选择输出目标':'请选择实体输入')} />
  <p className="hint">{related.length} 条关系 · 点选切换</p>
  <div className="relation-cards">{groupRelations(related,isInput).flatMap(card=>card.region?[card]:card.rows.map(r=>({...card,key:r.b.id,rows:[r]}))).map(card=>{
   const first=card.rows[0],id=isInput?first.input:first.b.target;
   const title=card.region&&!isInput?[...new Set(card.rows.map(r=>labelTarget(r.b.target,output)))].join(' · '):label(id);
   return <article className={'relation-card '+(card.rows.some(r=>activeId?r.b.id===activeId:(isInput?r.input===selected:r.b.target===selected))?'is-selected':'')} key={card.key}>
    {card.region?<>
     <button className={"relation-endpoint "+(isInput&&controlActive(live,id)?"physically-down":"")} data-endpoint={id} aria-pressed={id===selected} title={title} onClick={()=>{onEdit(first);setDetailsOpen(true)}}>{title}</button>
     <small>{regionNames[card.key]??(card.region==='direction'?'方向区域':'外环区域')}</small>
     <details className="region-card-settings"><summary>调整映射</summary>{card.rows.map(r=><div className="relation-mode" key={r.b.id}><button onClick={()=>onEdit(r)}>{mode(r)}</button>{remove(r)}<EndpointChoice items={choices} value={isInput?r.input:r.b.target} label={isInput?'切换输入':'切换输出'} onSelect={v=>onReplace(r,v)}/></div>)}</details>
    </>:<>
     <EndpointChoice appearance="card" physicallyDown={isInput&&controlActive(live,id)} items={choices} value={id} label={isInput?'切换输入':id?'切换输出':'未映射'} onSelect={v=>onReplace(first,v)}/>
     <div className="relation-mode"><button onClick={()=>{onEdit(first);setDetailsOpen(true)}}>{mode(first)}</button>{remove(first)}</div>
    </>}
   </article>;
  })}</div>
  <Popover.Root open={pickerOpen} onOpenChange={setPickerOpen}><Popover.Trigger asChild><button className="new-mapping-trigger" onClick={e=>e.stopPropagation()}>＋ 新映射</button></Popover.Trigger><Popover.Portal><Popover.Content className="mapping-choice-popover" side="bottom" align="start" sideOffset={8} collisionPadding={16} onClick={e=>e.stopPropagation()} onKeyDown={e=>e.stopPropagation()}><header>选择{isInput?'实体输入':'输出目标'}<Popover.Close aria-label="关闭选择">×</Popover.Close></header><nav aria-label="控件分类">{groups.map(g=><button key={g} onClick={e=>{const root=e.currentTarget.closest('.mapping-choice-popover');root?.querySelector(`[data-choice-group="${g}"]`)?.scrollIntoView({block:'start'})}}>{g}</button>)}</nav><div className="mapping-choice-scroll">{groups.map(g=><section key={g} data-choice-group={g}><h4>{g}</h4>{choices.filter(c=>group(c)===g).map(c=><button key={c.id} onClick={()=>{onSelect(c.id);setPickerOpen(false)}}>{cameraTargets.some(t=>t.id===c.id)&&<CameraIcon target={c.id}/>}<span translate={("customLabel" in c&&c.customLabel)?"no":undefined}>{c.label}</span><small>{['stick','axis','trigger'].includes(c.kind)?'轴':c.kind==='motion'?'运动':c.kind==='impulse'?'事件':'键'}</small></button>)}</section>)}</div></Popover.Content></Popover.Portal></Popover.Root>
  {selected&&<section className="relation-details"><button className="relation-details-heading" onClick={()=>setDetailsOpen(!detailsOpen)}>{detailsOpen?'▾':'▸'} {label(selected)} · {details.length} 条{isInput?'输出':'来源'}</button>
   {detailsOpen&&<RelationPager activeId={activeId} resetKey={selected}>{details.map(r=><div className={'relation-detail-row '+((activeId?r.b.id===activeId:(isInput?r.b.target===target:r.input===input))?'is-current':'')} data-relation-id={r.b.id} key={r.b.id}><button onClick={()=>onEdit(r)}>{isInput?labelTarget(r.b.target,output):(inputName(r.input))}<small>{mode(r)}</small>{(activeId?r.b.id===activeId:(isInput?r.b.target===target:r.input===input))&&<span className="current-relation">{isInput?'当前输出映射':'当前输入映射'}</span>}</button>{remove(r)}</div>)}
   {!details.length&&<p className="hint">当前所选尚无映射。</p>}
</RelationPager>}
  </section>}
 </div>;
}

