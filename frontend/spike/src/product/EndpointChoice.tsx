import {useState} from 'react';
import {ChevronDown} from 'lucide-react';
import {Popover} from 'radix-ui';
import {entitySubgroup,type Entity} from './EntityList';
export const endpointGroup=(c:Entity)=>c.kind==='camera'?'视角':c.id.startsWith('key:')?'键盘':c.id.startsWith('mouse:')?'鼠标':(['stick','axis','trigger'].includes(c.kind)?'轴':'按键')+' · '+entitySubgroup(c);
export function EndpointChoice({items,value,label,onSelect,appearance='field',physicallyDown=false}:{items:Entity[];value:string;label:string;onSelect:(id:string)=>void;appearance?:'field'|'card';physicallyDown?:boolean}){
 const [open,setOpen]=useState(false);
 const groups=[...new Set(items.map(endpointGroup))];
 return <Popover.Root open={open} onOpenChange={setOpen}><Popover.Trigger asChild><button type="button" className={`endpoint-choice endpoint-choice--${appearance}${appearance==='card'?' relation-endpoint':''}${physicallyDown?' physically-down':''}`} aria-label={label} onClick={e=>e.stopPropagation()}><span>{items.find(i=>i.id===value)?.label??label}</span><ChevronDown size={16} aria-hidden="true"/></button></Popover.Trigger><Popover.Portal><Popover.Content className="mapping-choice-popover" side="bottom" align="start" sideOffset={8} collisionPadding={16} onClick={e=>e.stopPropagation()}><header>{label}<Popover.Close aria-label="关闭选择">×</Popover.Close></header><nav aria-label="控件分类">{groups.map(g=><button key={g} onClick={e=>e.currentTarget.closest('.mapping-choice-popover')?.querySelector(`[data-choice-group="${g}"]`)?.scrollIntoView({block:'start'})}>{g}</button>)}</nav><div className="mapping-choice-scroll">{groups.map(g=><section key={g} data-choice-group={g}><h4>{g}</h4>{items.filter(c=>endpointGroup(c)===g).map(c=><button key={c.id} aria-pressed={c.id===value} onClick={()=>{onSelect(c.id);setOpen(false)}}><span translate={c.customLabel?'no':undefined}>{c.label}</span></button>)}</section>)}</div></Popover.Content></Popover.Portal></Popover.Root>;
}
