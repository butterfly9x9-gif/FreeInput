import {useState} from 'react';
import {Popover} from 'radix-ui';
import {ChevronDown,PanelsTopLeft} from 'lucide-react';
import {activeLayout,compatibleLayouts,deleteLayout,selectLayout} from './controlLayouts';
type Device=Parameters<typeof compatibleLayouts>[0];
export function LayoutPicker({device,onError}:{device:Device;onError:(s:string)=>void}){
 const [open,setOpen]=useState(false),[remove,setRemove]=useState<{id:string;name:string}|null>(null);
 const current=activeLayout(device),layouts=compatibleLayouts(device);
 const run=(fn:()=>void)=>{try{fn();onError('')}catch(e){onError((e as Error).message)}};
 return <div className="layout-picker"><Popover.Root open={open} onOpenChange={setOpen}><Popover.Trigger asChild><button className="layout-picker-trigger" aria-label="选择布局" title={current?.name??'此设备默认布局'}><PanelsTopLeft size={16}/><span className="layout-picker-value"><small>选择布局</small><strong translate="no">{current?.name??'此设备默认布局'}</strong></span><ChevronDown size={14}/></button></Popover.Trigger><Popover.Portal><Popover.Content className="layout-picker-menu" align="start" sideOffset={6} collisionPadding={12} onClick={e=>e.stopPropagation()}>

 <div className="layout-picker-list" aria-label="可用布局">{[{id:'',name:'此设备默认布局'},...layouts].map(p=><div className="layout-picker-row" key={p.id}><button aria-pressed={(current?.id??'')===p.id} onClick={()=>run(()=>{selectLayout(device,p.id);setOpen(false)})}><span translate={p.id&&!p.id.startsWith('builtin:')?'no':undefined}>{p.name}</span>{(current?.id??'')===p.id&&<span>✓</span>}</button>{p.id&&!p.id.startsWith('builtin:')&&<button className="layout-delete" aria-label={'删除布局 '+p.name} title="删除布局" onClick={()=>{setRemove(p);setOpen(false)}}>×</button>}</div>)}</div></Popover.Content></Popover.Portal></Popover.Root>
 {remove&&<div className="layout-delete-confirm" role="alertdialog" aria-label="删除布局"><strong translate="no">{remove.name}</strong><p>仅删除布局，不删除映射配置。</p><div><button onClick={()=>setRemove(null)}>取消</button><button onClick={()=>run(()=>{deleteLayout(device,remove.id);setRemove(null)})}>删除布局</button></div></div>}
 </div>;
}
