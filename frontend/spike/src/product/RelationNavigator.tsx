import {entitySubgroup,type Entity} from './EntityList';
import {useControlLayouts} from './useControlLayouts';
import {resolvePair} from './controlLayouts';
import {useInputSnapshot,controlActive} from './InputMonitor';
import {CameraIcon} from './CameraIcon';
import {relationLabel} from './relationLabel';
import {Popover} from 'radix-ui';
import {keyboardLayout} from './KeyboardArt';
import {useState,useEffect} from 'react';
import {mappingInputControls,devices,behaviorNames,names,type Behavior} from './model';
import {cameraTargets,mappingPadTargets,mouseTargets,labelTarget} from './capabilities';
export type Relation={input:string;b:Behavior};
export function RelationNavigator({side,input,target,output,device,relations,onSelect,onEdit,onRemove}:{device:string;side:'input'|'output';input:string;target:string;output:string;relations:Relation[];onSelect:(id:string)=>void;onEdit:(r:Relation)=>void;onRemove:(r:Relation)=>void}){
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
 const isInput=side==='input',selected=isInput?input:target,anchor=isInput?target:input;
 const inputName=(id:string)=>inputs.find(c=>c.id===id)?.label??resolvePair(id,devices.find(d=>d.id===device)?.controls??[])?.label??names[id]??id;
 const label=(id:string)=>isInput?inputName(id):labelTarget(id,output);
 const related=relations.filter(r=>isInput?r.b.target===target:r.input===input);
 const ids=[...new Set(related.map(r=>isInput?r.input:r.b.target))];if(selected&&!ids.includes(selected))ids.unshift(selected);
 const [page,setPage]=useState(0),[,setDetailPage]=useState(0),[detailsOpen,setDetailsOpen]=useState(true);
 const [compact,setCompact]=useState(innerHeight<900);useEffect(()=>{const resize=()=>setCompact(innerHeight<900);addEventListener('resize',resize);return()=>removeEventListener('resize',resize)},[]);
 const count=compact?2:4;
 useEffect(()=>{setPage(Math.max(0,Math.floor(ids.indexOf(selected)/count)));setDetailPage(0)},[selected,anchor,count]);
 const [modePages,setModePages]=useState<Record<string,number>>({});
 const current=Math.min(page,Math.max(0,Math.ceil(ids.length/count)-1));
 const details=selected?relations.filter(r=>isInput?r.input===selected:r.b.target===selected):[];

 const mode=(r:Relation)=>relationLabel(device,r.input,r.b,output);
 const remove=(r:Relation)=><button className="remove-relation" aria-label={`删除 ${inputName(r.input)} ${mode(r)} → ${labelTarget(r.b.target,output)}`} onClick={e=>{e.stopPropagation();onRemove(r)}}>×</button>;
 return <div className="relation-navigator" onClick={e=>{if((e.target as Element).closest("button"))e.stopPropagation()}} onKeyDown={e=>{if((e.target as Element).closest("button"))e.stopPropagation()}}>
  <small>{isInput?'实体输入':'目标输出'}</small>
  <h2>{anchor?(isInput?`实体输入 → ${labelTarget(target,output)}`:`${inputName(input)} → 输出目标`):(!input&&!target?'未选择任何实体输入或虚拟输出':isInput?'请选择输出目标':'请选择实体输入')}</h2>
  <p className="hint">{related.length} 条关系 · 点选切换</p>
  <div className="relation-cards">{ids.slice(current*count,current*count+count).map(id=>{
   const rows=related.filter(r=>isInput?r.input===id:r.b.target===id);
   const mp=Math.min(modePages[id]??0,Math.max(0,Math.ceil(rows.length/2)-1));
   return <article className={'relation-card '+(id===selected?'is-selected':'')} key={id}>
    <button className={"relation-endpoint "+(isInput&&controlActive(live,id)?"physically-down":"")} data-endpoint={id} aria-pressed={id===selected} title={label(id)} aria-label={label(id)} onClick={()=>{onSelect(id);setDetailPage(0);setDetailsOpen(true)}}>{label(id)}</button>
    {rows.length?rows.slice(mp*2,mp*2+2).map(r=><div className="relation-mode" data-relation-id={r.b.id} key={r.b.id}><button onClick={()=>onEdit(r)}>{mode(r)}</button>{remove(r)}</div>):<small>未映射</small>}
    {rows.length>2&&<div className="relation-pages"><button aria-label="上一组行为" disabled={!mp} onClick={()=>setModePages({...modePages,[id]:mp-1})}>‹</button><span>{mp+1}/{Math.ceil(rows.length/2)}</span><button aria-label="下一组行为" disabled={(mp+1)*2>=rows.length} onClick={()=>setModePages({...modePages,[id]:mp+1})}>›</button></div>}
   </article>;
  })}</div>
  <Popover.Root open={pickerOpen} onOpenChange={setPickerOpen}><Popover.Trigger asChild><button className="new-mapping-trigger" onClick={e=>e.stopPropagation()}>＋ 新映射</button></Popover.Trigger><Popover.Portal><Popover.Content className="mapping-choice-popover" side="bottom" align="start" sideOffset={8} collisionPadding={16} onClick={e=>e.stopPropagation()} onKeyDown={e=>e.stopPropagation()}><header>选择{isInput?'实体输入':'输出目标'}<Popover.Close aria-label="关闭选择">×</Popover.Close></header><nav aria-label="控件分类">{groups.map(g=><button key={g} onClick={e=>{const root=e.currentTarget.closest('.mapping-choice-popover');root?.querySelector(`[data-choice-group="${g}"]`)?.scrollIntoView({block:'start'})}}>{g}</button>)}</nav><div className="mapping-choice-scroll">{groups.map(g=><section key={g} data-choice-group={g}><h4>{g}</h4>{choices.filter(c=>group(c)===g).map(c=><button key={c.id} onClick={()=>{onSelect(c.id);setPickerOpen(false)}}>{cameraTargets.some(t=>t.id===c.id)&&<CameraIcon target={c.id}/>}<span translate={("customLabel" in c&&c.customLabel)?"no":undefined}>{c.label}</span><small>{['stick','axis','trigger'].includes(c.kind)?'轴':c.kind==='motion'?'运动':c.kind==='impulse'?'事件':'键'}</small></button>)}</section>)}</div></Popover.Content></Popover.Portal></Popover.Root>
  {ids.length>count&&<div className="relation-pages"><button disabled={!current} onClick={()=>setPage(current-1)}>上一组</button><span>{current+1}/{Math.ceil(ids.length/count)}</span><button disabled={(current+1)*count>=ids.length} onClick={()=>setPage(current+1)}>下一组</button></div>}
  {selected&&<section className="relation-details"><button className="relation-details-heading" onClick={()=>setDetailsOpen(!detailsOpen)}>{detailsOpen?'▾':'▸'} {label(selected)} · {details.length} 条{isInput?'输出':'来源'}</button>
   {detailsOpen&&<>{details.map(r=><div className="relation-detail-row" data-relation-id={r.b.id} key={r.b.id}><button onClick={()=>onEdit(r)}>{isInput?labelTarget(r.b.target,output):(inputName(r.input))}<small>{mode(r)}</small></button>{remove(r)}</div>)}
   {!details.length&&<p className="hint">当前所选尚无映射。</p>}
</>}
  </section>}
 </div>;
}

