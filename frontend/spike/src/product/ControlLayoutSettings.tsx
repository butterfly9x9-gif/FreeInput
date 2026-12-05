import {InputReconnect} from './InputReconnect';
import {translateText,verbatim} from './i18n';
import {useState,useEffect} from 'react';
import {devices} from './model';
import {layoutBaseControls,activeLayout,compatibleLayouts,changeLayout,deleteLayout,selectLayout,roleLabels,pairId,type ControlRole,type LayoutGroup} from './controlLayouts';
import {useControlLayouts} from './useControlLayouts';

export function ControlLayoutSettings({device,editing,setEditing}:{device:string;editing:boolean;setEditing:(v:boolean)=>void}){
 useControlLayouts();const d=devices.find(v=>v.id===device),[error,setError]=useState(''),[control,setControl]=useState(''),[type,setType]=useState<LayoutGroup['type']>('stick'),[members,setMembers]=useState<string[]>([]),[name,setName]=useState('');
 useEffect(()=>{const pick=(e:Event)=>{const v=(e as CustomEvent).detail;if(v?.device===device)setControl(v.id)},fail=(e:Event)=>setError((e as CustomEvent<string>).detail);window.addEventListener('freeinput:layout-select',pick);window.addEventListener('mapper:layout-error',fail);return()=>{window.removeEventListener('freeinput:layout-select',pick);window.removeEventListener('mapper:layout-error',fail)}},[device]);
 if(!d?.controls?.length)return <div className="layout-tools"><span>控件布局</span><button onClick={()=>setEditing(!editing)}>{editing?'完成布局':'调整布局'}</button><InputReconnect/></div>;
 const p=activeLayout(d),raw=layoutBaseControls(d),selected=raw.find(c=>c.id===control)??raw[0];
 const run=(fn:()=>void)=>{try{fn();setError('')}catch(e){setError(e instanceof Error?e.message:String(e))}};
 const choices=raw.filter(c=>c.kind===(type==='stick'?'axis':'digital'));
 const slots=type==='stick'?['X 轴','Y 轴']:type==='dpad'?['上','右','下','左']:['上方','右侧','下方','左侧'];
 return <div className="layout-settings" onClick={e=>e.stopPropagation()}>
  <div className="layout-tools"><label>选择布局 <select aria-label="选择布局" value={p?.id??''} onChange={e=>run(()=>selectLayout(d,e.target.value))}><option value="">此设备默认布局</option>{compatibleLayouts(d).map(v=><option key={v.id} value={v.id} translate={v.id.startsWith('builtin:')?undefined:'no'}>{v.name}</option>)}</select></label><button aria-pressed={editing} onClick={()=>setEditing(!editing)}>{editing?'完成布局':'调整布局'}</button><button onClick={()=>run(()=>{changeLayout(d,()=>{},true);setEditing(true)})}>另存布局</button><InputReconnect/></div>
  {editing&&<div className="layout-customizer">
   <p className="hint">拖动下方控件调整位置。修改自动保存；分类和名称不改变真实轴／按键类型。相同控件结构的设备可共用布局。</p>
   <div className="layout-fields"><label>布局名称 <input key={p?.id??'default'} aria-label="布局名称" defaultValue={p?.name??'我的布局'} maxLength={60} onBlur={e=>{if(e.target.value!==p?.name)run(()=>changeLayout(d,v=>{v.name=e.target.value.trim()}))}}/></label><button onClick={()=>run(()=>changeLayout(d,v=>{v.offsets={}}))}>重置位置</button>{p&&<button onClick={()=>{if(confirm('删除这个布局？已有映射会保留原始输入绑定。'))run(()=>deleteLayout(d))}}>删除布局</button>}</div>
   <div className="layout-fields"><label>选择控件 <select aria-label="编辑控件" value={selected.id} onChange={e=>setControl(e.target.value)}>{raw.map(c=><option key={c.id} value={c.id}>{verbatim(p?.controls[c.id]?.label??translateText(c.label))} · {c.label}</option>)}</select></label><label>显示名称 <input key={(p?.id??'default')+selected.id} aria-label="控件显示名称" defaultValue={p?.controls[selected.id]?.label??selected.label} maxLength={40} onBlur={e=>run(()=>changeLayout(d,v=>{v.controls[selected.id]={...v.controls[selected.id],label:e.target.value.trim()}}))}/></label><label>控件分类 <select aria-label="控件分类" value={p?.controls[selected.id]?.role??''} onChange={e=>run(()=>changeLayout(d,v=>{v.controls[selected.id]={...v.controls[selected.id],role:e.target.value as ControlRole||undefined}}))}><option value="">设备默认</option>{Object.entries(roleLabels).map(([id,label])=><option key={id} value={id}>{label}</option>)}</select></label></div>
   <details><summary>组合摇杆、十字键与面键</summary><p className="hint">摇杆按 X、Y 顺序绑定两个轴；四键组合只改变排列，仍可分别映射。已有映射不会因更换布局而改绑。</p>
    {p?.groups.map(g=><div className="layout-group-row" key={g.id}><input aria-label="组合名称" key={g.id} defaultValue={g.label} maxLength={40} onBlur={e=>run(()=>changeLayout(d,v=>{v.groups.find(a=>a.id===g.id)!.label=e.target.value.trim()}))}/><span>{g.members.map(id=>p.controls[id]?.label??raw.find(c=>c.id===id)?.label??id).join(' · ')}</span><button onClick={()=>run(()=>changeLayout(d,v=>{v.groups=v.groups.filter(a=>a.id!==g.id);delete v.offsets[g.id]}))}>解除组合</button></div>)}
    <div className="layout-fields"><label>组合类型 <select value={type} onChange={e=>{setType(e.target.value as LayoutGroup['type']);setMembers([])}}><option value="stick">双轴摇杆</option><option value="dpad">十字键</option><option value="face">面键</option></select></label><label>组合名称 <input value={name} maxLength={40} onChange={e=>setName(e.target.value)} placeholder={type==='stick'?'例如：左摇杆':'例如：方向键'}/></label></div>
    <div className="layout-fields layout-members">{slots.map((slot,i)=><label key={slot}>{slot}<select aria-label={'组合 '+slot} value={members[i]??''} onChange={e=>setMembers(v=>{const next=[...v];next[i]=e.target.value;return next})}><option value="">请选择</option>{choices.map(c=><option key={c.id} value={c.id} disabled={members.some((m,j)=>m===c.id&&j!==i)}>{verbatim(p?.controls[c.id]?.label??translateText(c.label))}</option>)}</select></label>)}</div><div className="layout-fields layout-add"><button disabled={!slots.every((_,i)=>members[i])} onClick={()=>run(()=>{changeLayout(d,v=>{v.groups.push({id:type==='stick'?pairId(members[0],members[1]):crypto.randomUUID(),type,label:name.trim()||(type==='stick'?'组合摇杆':type==='dpad'?'十字键':'面键'),members:members.slice(0,slots.length)})});setMembers([]);setName('')})}>添加组合</button></div>
   </details>
  </div>}
  {error&&<p role="alert">{error}</p>}
 </div>;
}


