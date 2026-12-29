import {TouchTargetPicker} from './TouchTargetPicker';
import {useId,useRef,useState} from 'react';
import type {DirectionMap} from './model';
import {labelTarget} from './capabilities';
import {NumberField} from './controls';
import {directionSlices,resizeDirection,sectorMembers} from './directionGeometry';
import './direction-editor.css';
export const sectorArrow=(center:number)=>['↑','↗','→','↘','↓','↙','←','↖'][((Math.round(center/45)%8)+8)%8];
export const directionDefaults=(mode:DirectionMap['mode']):DirectionMap=>({enabled:true,mode,threshold:35,outer:100,sectors:Array.from({length:mode==='eight'?8:4},(_,i)=>({id:i,center:i*(mode==='eight'?45:90),width:mode==='overlap'?135:mode==='eight'?45:90,target:''}))});
export function StickDirections({value:v,output,target,selected,onSelect,onChange}:{value:DirectionMap;output:string;target:string;selected:number;onSelect:(i:number)=>void;onChange:(v:DirectionMap)=>void}){
 const svg=useRef<SVGSVGElement>(null),drag=useRef<{index:number;edge:-1|1}|'preview'|null>(null),[preview,setPreview]=useState(false),[probe,setProbe]=useState<{x:number;y:number;members:number[]}|null>(null);
 const id=useId().replace(/:/g,''),s=v.sectors[selected]??v.sectors[0],slices=directionSlices(v);
 const point=(a:number,r=100)=>[150+Math.sin(a*Math.PI/180)*r,150-Math.cos(a*Math.PI/180)*r];
 const wedge=(start:number,end:number)=>`M150 150 L${point(start)} A100 100 0 ${end-start>180?1:0} 1 ${point(end)} Z`;
 const angleAt=(e:{clientX:number;clientY:number})=>{const p=svg.current!.createSVGPoint();p.x=e.clientX;p.y=e.clientY;return p.matrixTransform(svg.current!.getScreenCTM()!.inverse())};
 const tryPoint=(e:{clientX:number;clientY:number})=>{const q=angleAt(e),x=q.x-150,y=150-q.y,r=Math.hypot(x,y),a=Math.atan2(x,y)*180/Math.PI,candidates=sectorMembers(v,a);setProbe(old=>({x:x/Math.max(1,r/100),y:y/Math.max(1,r/100),members:candidates.filter(i=>(v.outer===undefined||v.outer===100||r<v.outer)&&r>=v.threshold*(old?.members.includes(i) ? .85 : 1))}))};
 const start=(e:React.PointerEvent,edge:-1|1)=>{e.preventDefault();e.stopPropagation();drag.current={index:selected,edge};svg.current!.setPointerCapture(e.pointerId)};
 const finish=()=>{drag.current=null;setProbe(null)};
 const changeMode=(mode:DirectionMap['mode'])=>{const n=directionDefaults(mode);n.threshold=v.threshold;n.outer=v.outer??100;n.sectors.forEach((s,i)=>{const previous=i*(mode==='eight'?45:90)/(v.mode==='eight'?45:90);s.target=Number.isInteger(previous)?v.sectors[previous]?.target??'':''});onChange(n);onSelect(0);finish()};
 return <div className="direction-editor">
  <div className="direction-wheel">
   <div className="direction-view-toggle"><button aria-pressed={!preview} onClick={()=>{setPreview(false);finish()}}>调整区域</button><button aria-pressed={preview} onClick={()=>{setPreview(true);finish()}}>试推预览</button></div>
   <svg ref={svg} viewBox="0 0 300 300" aria-label="摇杆方向区域" onPointerDown={e=>{if(preview){drag.current='preview';e.currentTarget.setPointerCapture(e.pointerId);tryPoint(e)}}} onPointerMove={e=>{if(drag.current==='preview'){tryPoint(e);return}if(!drag.current)return;const q=angleAt(e);onChange(resizeDirection(v,drag.current.index,drag.current.edge,Math.atan2(q.x-150,150-q.y)*180/Math.PI))}} onPointerUp={finish} onPointerCancel={finish} onLostPointerCapture={finish}>
    <defs><pattern id={id} width="7" height="7" patternUnits="userSpaceOnUse" patternTransform="rotate(45)"><rect width="7" height="7" fill="var(--primary)" fillOpacity=".25"/><path d="M0 0V7" stroke="var(--primary)" strokeOpacity=".55" strokeWidth="2"/></pattern></defs>
    <circle cx="150" cy="150" r="100" fill="var(--background)"/>
    {slices.map((a,i)=><path className="direction-slice" data-members={a.members.join(',')} key={i} d={wedge(a.start,a.end)} fill={a.members.length>1?`url(#${id})`:a.members.length?'var(--primary)':'var(--muted)'} fillOpacity={a.members.length>1?1:a.members.includes(selected)?.38:.12} stroke="var(--border)" onClick={()=>{if(!preview&&a.members.length)onSelect(a.members.includes(selected)?selected:a.members[0])}}/>)}
    {probe&&probe.members.map(i=><path key={i} d={wedge(v.sectors[i].center-v.sectors[i].width/2,v.sectors[i].center+v.sectors[i].width/2)} fill="var(--primary)" fillOpacity=".23" stroke="var(--primary)" strokeWidth="2" pointerEvents="none"/>)}
    <circle cx="150" cy="150" r={(100+(v.outer??100))/2} fill="none" stroke="var(--background)" strokeOpacity=".75" strokeWidth={100-(v.outer??100)} pointerEvents="none"/><circle cx="150" cy="150" r={v.outer??100} fill="none" stroke="var(--primary)" strokeDasharray="4 3" pointerEvents="none"/>
    <circle cx="150" cy="150" r={v.threshold} fill="var(--background)" stroke="var(--muted-foreground)" strokeDasharray="3 4" pointerEvents="none"/>
    <text x="150" y="154" textAnchor="middle" className="direction-neutral" pointerEvents="none">{v.threshold}%</text>
    {v.sectors.map((item,i)=>{const p=point(item.center,125);return <g key={item.id} role="button" tabIndex={0} aria-label={`选择方向 ${sectorArrow(item.center)}`} onClick={()=>onSelect(i)} onKeyDown={e=>{if(e.key==='Enter'||e.key===' '){e.preventDefault();onSelect(i)}}}><circle cx={p[0]} cy={p[1]} r="17" fill={selected===i?'var(--primary)':'var(--card)'} stroke="var(--border)"/><text x={p[0]} y={p[1]+5} textAnchor="middle" fill={selected===i?'var(--primary-foreground)':'var(--foreground)'} pointerEvents="none">{sectorArrow(item.center)}</text></g>})}
    {!preview&&(v.mode==='overlap'?[-1,1] as const:[1] as const).map(edge=>{const p=point(s.center+edge*s.width/2);return <g key={edge} className="direction-boundary" role="slider" tabIndex={0} aria-label={`方向边界 ${edge===1?'顺时针':'逆时针'}`} aria-valuemin={2} aria-valuemax={v.mode==='overlap'?178:360} aria-valuenow={Math.round(s.width)} onPointerDown={e=>start(e,edge)} onKeyDown={e=>{if(e.key.startsWith('Arrow')){e.preventDefault();const delta=e.key==='ArrowRight'||e.key==='ArrowUp'?1:-1;onChange(resizeDirection(v,selected,edge,v.mode==='overlap'?s.center+edge*(s.width+delta)/2:s.center+s.width/2+delta))}}}><path d={`M150 150 L${p}`} stroke="var(--primary)" strokeWidth="2" pointerEvents="none"/><circle cx={p[0]} cy={p[1]} r="17" fill="transparent"/><circle cx={p[0]} cy={p[1]} r="8" fill="var(--primary)" stroke="var(--background)" strokeWidth="3" pointerEvents="none"/></g>})}
    {probe&&<circle cx={150+probe.x} cy={150-probe.y} r="7" fill="var(--foreground)" stroke="var(--background)" strokeWidth="2" pointerEvents="none"/>}
   </svg>
   <div className="direction-legend"><span>浅色 · 单键</span><span>斜纹 · 双键同时触发</span></div>
   <div className="direction-probe" aria-live="polite">{preview?(probe?(probe.members.length?probe.members.map(i=>`${sectorArrow(v.sectors[i].center)} ${v.sectors[i].target?labelTarget(v.sectors[i].target,output):'未映射'}`).join(' ＋ '):'静止范围 / 无触发区域'):'在圆盘内按住并拖动，预览触发'): '选中方向后，拖动亮色手柄调整范围'}</div>
   <small className="hint">试推仅预览，不发送真实按键。</small>
  </div>
  <div className="direction-fields"><h3>摇杆方向 → 按键</h3>
   <label>方向划分<select aria-label="摇杆方向划分" value={v.mode} onChange={e=>changeMode(e.target.value as DirectionMap['mode'])}><option value="four">四向 · 独立扇区</option><option value="eight">八向 · 八个独立扇区</option><option value="overlap">八向 · 四个按键重叠触发</option></select></label>
   <p className="hint">{v.mode==='overlap'?'四个正方向各自映射一个按键。相邻范围相交的斜纹区同时触发两个按键；左右边界对称调整。':'每个扇区独立映射。拖动顺时针边界会同时调整相邻扇区。'} 切换划分会重置边界，保留同方向目标。</p>
   <div className="direction-picks">{v.sectors.map((item,i)=><button key={item.id} aria-pressed={selected===i} onClick={()=>onSelect(i)}><strong>{sectorArrow(item.center)}</strong><span>{item.target?labelTarget(item.target,output):'未映射'}</span><small>{Math.round(item.width)}°</small></button>)}</div>
   <p className="hint">点击上方任意方向，再在此处选择该方向的按键。每个方向独立保存。</p>
   <TouchTargetPicker kind="digital" output={output} value={s.target} onSelect={target=>{const next=structuredClone(v);next.sectors[selected].target=target;onChange(next)}}/>
   <NumberField label="所选方向范围" value={Math.round(s.width*10)/10} min={2} max={v.mode==='overlap'?178:s.width+v.sectors[(selected+1)%v.sectors.length].width-2} step={1} unit="°" onChange={w=>onChange(resizeDirection(v,selected,1,v.mode==='overlap'?s.center+w/2:s.center-s.width/2+w))}/>
   <label>触发行程 · {v.threshold}%<input aria-label="方向触发行程" type="range" min="1" max={(v.outer??100)-1} value={v.threshold} onChange={e=>onChange({...v,threshold:+e.target.value})}/></label>
   <label>外边界 · {v.outer??100}%<input aria-label="方向外边界" type="range" min={v.threshold+1} max="100" value={v.outer??100} onChange={e=>onChange({...v,outer:+e.target.value})}/></label><p className="hint">只在触发行程与外边界之间触发方向键。100% 包含满推；更小的值把外侧留给外环，也可与外环重叠。</p>
   <p className="direction-assignment">{sectorArrow(s.center)} → <strong>{labelTarget(target,output)}</strong><small>选择目标后自动保存此方向</small></p>
  </div>
 </div>;
}
