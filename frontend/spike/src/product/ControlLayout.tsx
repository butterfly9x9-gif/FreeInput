import type {LayoutInteraction} from './LayoutControlActions';
import {devices} from './model';
import {packControls,controlSize,avoidControlOverlap} from './controlPacking';
import {activeLayout,changeLayout} from './controlLayouts';
import {ControlLayoutSettings} from './ControlLayoutSettings';
import {useControlLayouts} from './useControlLayouts';
import {TouchContacts} from './TouchContacts';
import {controlPositions,stickClickTarget} from './controlVisuals';
import {useState,useRef,useLayoutEffect,useId,type PointerEvent} from "react";
import {useInputSnapshot} from "./InputMonitor";
import type {ArtControl} from "./ControllerArt";
import {controlSlot,type GamepadAsset} from "./deviceAssets";
// Layout is a presentation of available controls. It never adds capabilities.
export function ControlLayout({asset,controls,selected,mapped,onSelect,label,className,layoutKey,ungrouped=false}:{layoutKey?:string;ungrouped?:boolean;asset:GamepadAsset;controls:ArtControl[];selected:string;mapped:string[];onSelect:(id:string)=>void;label:string;className:string}) {
 useControlLayouts();
 const scope=useId(),[interaction,setInteraction]=useState<LayoutInteraction|null>(null),[focused,setFocused]=useState('');
 const live=useInputSnapshot();
 const frame=useRef<HTMLDivElement>(null),[frameWidth,setFrameWidth]=useState(600);
 useLayoutEffect(()=>{const element=frame.current;if(!element)return;const observer=new ResizeObserver(([entry])=>setFrameWidth(entry.contentRect.width));observer.observe(element);return()=>observer.disconnect()},[]);
 // Size controls gently while giving the entire panel a real, draggable coordinate space.
 // Stored X offsets stay in the original 600-unit coordinate system across window sizes.
 const scale=frameWidth<600?Math.max(1,frameWidth)/600:Math.min(1.5,Math.sqrt(frameWidth/600));
 const viewWidth=Math.max(600,frameWidth/scale),spread=viewWidth/600;
 const device=devices.find(d=>layoutKey==='input:'+d.id),preset=device?activeLayout(device):undefined;
 const clusters=preset?.groups.filter(g=>g.type==='dpad'||g.type==='face')??[];
 const memberGroup=(id:string)=>clusters.find(g=>g.members.includes(id));
 const units=[...(preset?.groups.map(g=>g.id)??[]),...controls.filter(c=>!preset?.groups.some(g=>g.id===c.id||g.members.includes(c.id))).map(c=>c.id)];
 const customCenter=(id:string):[number,number]=>{const n=Math.max(0,units.indexOf(id));let y=100;for(let row=0;row<Math.floor(n/3);row++)y+=units.slice(row*3,row*3+3).some(id=>preset?.groups.some(g=>g.id===id))?170:95;return [100+n%3*200,y]};
 const editable=!!layoutKey?.startsWith("input:");
 const storageKey='mapper-control-layout-v2:'+(layoutKey??('output:'+asset));
 type Offsets=Record<string,[number,number]>;
 const read=():Offsets=>{try{const value=JSON.parse(localStorage.getItem(storageKey)??'{}');return Object.fromEntries(Object.entries(value).filter(([,v])=>Array.isArray(v)&&v.length===2&&v.every(n=>typeof n==='number'&&Number.isFinite(n)&&Math.abs(n)<=600))) as Offsets}catch{return {}}};
 const [editing,setEditing]=useState(false),[saved,setSaved]=useState<{key:string;offsets:Offsets}>(()=>({key:storageKey,offsets:read()}));
 const offsets=editable?(preset?.offsets??(saved.key===storageKey?saved.offsets:read())):{};
 const drag=useRef<{id:string;start:[number,number];offset:[number,number];bounds:[number,number,number,number];spread:number}|null>(null);
 const save=(next:Offsets)=>{if(device?.controls?.length){try{changeLayout(device,p=>{p.offsets=next})}catch(e){window.dispatchEvent(new CustomEvent("mapper:layout-error",{detail:String(e)}))}return;}setSaved({key:storageKey,offsets:next});try{localStorage.setItem(storageKey,JSON.stringify(next))}catch{/* layout still works when storage is unavailable */}};
 const group=(c:ArtControl)=>{
  const custom=memberGroup(c.id);if(custom)return custom.id;
  if(ungrouped)return c.id;
  const stick=({L3:'LS',R3:'RS','pad:ls':'pad:left-stick','pad:rs':'pad:right-stick'} as Record<string,string>)[c.id];
  if(stick)return stick;
  const slot=controlSlot(c.id);
  return ['up','down','left','right'].includes(slot)?'dpad':['north','south','west','east'].includes(slot)?'face':c.id;
 };
 const point=(e:PointerEvent<SVGGElement>):[number,number]=>{const svg=e.currentTarget.ownerSVGElement!,p=svg.createSVGPoint();p.x=e.clientX;p.y=e.clientY;const q=p.matrixTransform(svg.getScreenCTM()!.inverse());return [q.x,q.y]};

 const sony=asset.startsWith("dual");
 const slots=controlPositions(asset);
 const dpad=[sony?110:205,sony?212:338];
 const extra=controls.filter(c=>!slots[controlSlot(c.id)]&&!slots[c.id]);
 const packed=packControls(controls);
 const base=(c:ArtControl,index:number):[number,number]=>{if(preset?.groups.length){const g=memberGroup(c.id);if(g){const [x,y]=customCenter(g.id),v=[[0,-36],[36,0],[0,36],[-36,0]][g.members.indexOf(c.id)];return [x+v[0],y+v[1]];}return customCenter(c.id)}return ungrouped?(packed.get(c.id)??[c.x,c.y]):slots[controlSlot(c.id)]??slots[c.id]??[75+(extra.indexOf(c)%4)*150,560+Math.floor(extra.indexOf(c)/4)*140];};
 const position=(c:ArtControl,index:number):[number,number]=>{
  const [x,y]=base(c,index),id=group(c);
  const anchor=memberGroup(c.id)?customCenter(id)[0]:!ungrouped&&id==='dpad'?dpad[0]:!ungrouped&&id==='face'?490:x;
  return [anchor*spread+x-anchor,y];
 };
 let height=Math.max(530,...controls.map((c,i)=>base(c,i)[1]+100));
 const bounds=(id:string):[number,number,number,number]=>{
  const members=controls.filter(c=>group(c)===id);
  if(!ungrouped&&(id==='dpad'||id==='face')){const [cx,cy]=id==='dpad'?dpad:[490,212];return [95/spread-cx,95-cy,(viewWidth-95)/spread-cx,height-95-cy];}
  if(clusters.some(g=>g.id===id)){const [cx,cy]=customCenter(id);return [95/spread-cx,95-cy,(viewWidth-95)/spread-cx,height-102-cy];}
  const boxes=members.map(c=>{const [x,y]=position(c,controls.indexOf(c)),rx=c.shape==='stick'?58:c.shape==='touch'?65:['trigger','shoulder','back'].includes(c.shape??'')?60:c.shape==='small'?40:26,ry=c.shape==='stick'?58:c.shape==='touch'?40:c.shape==='small'||['trigger','shoulder','back'].includes(c.shape??'')?24:38;return [x-rx,y-ry,x+rx,y+ry]});
  return [(12-Math.min(...boxes.map(b=>b[0])))/spread,12-Math.min(...boxes.map(b=>b[1])),(viewWidth-12-Math.max(...boxes.map(b=>b[2])))/spread,(height-12)-Math.max(...boxes.map(b=>b[3]))];
 };
 const requestedOffset=(id:string):[number,number]=>{const [x,y]=offsets[id]??[0,0],b=bounds(id);return [Math.max(b[0],Math.min(b[2],x)),Math.max(b[1],Math.min(b[3],y))]};
 const settled=new Map<string,[number,number]>();
 if(ungrouped&&!preset?.groups.length){
  const items=controls.map((c,i)=>{const [x,y]=position(c,i),[dx,dy]=requestedOffset(c.id),[w,h]=controlSize(c);return {id:c.id,x:x+dx*spread,y:y+dy,w,h};});
  for(const item of avoidControlOverlap(items)){const i=controls.findIndex(c=>c.id===item.id),[x,y]=position(controls[i],i);settled.set(item.id,[(item.x-x)/spread,item.y-y]);height=Math.max(height,item.y+item.h/2+24);}
 }
 const visibleOffset=(id:string):[number,number]=>settled.get(id)??requestedOffset(id);
 const move=(id:string,x:number,y:number,b=bounds(id))=>save({...offsets,[id]:[Math.max(b[0],Math.min(b[2],x)),Math.max(b[1],Math.min(b[3],y))]});
 const openMenu=(id:string,x:number,y:number)=>{if(!editable)return;setEditing(true);setFocused(id);window.dispatchEvent(new CustomEvent('freeinput:layout-menu',{detail:{device:device?.id,scope,id,x,y}}))};
 const present=(ids:string[])=>controls.some(c=>ids.includes(controlSlot(c.id)));
 const outline=(id:string,x:number,y:number)=>{const [dx,dy]=visibleOffset(id);x*=spread;return <g transform={`translate(${dx*spread} ${dy})`}><rect className="cluster-outline" x={x-62} y={y-62} width="124" height="124" rx="38" transform={`rotate(45 ${x} ${y})`}/></g>};
 return <div ref={frame} className="control-layout-frame" data-visual-mode="controls" data-device-layout={asset} data-layout-key={storageKey}>
 {editable&&<ControlLayoutSettings key={layoutKey} device={device?.id??""} editing={editing} setEditing={setEditing} scope={scope} onInteraction={setInteraction}/> }
 <svg viewBox={`0 0 ${viewWidth} ${height}`} className={"control-layout "+className+(editing?' layout-editing':'')} role="group" aria-label={label}>
 {clusters.map(g=>{const [x,y]=customCenter(g.id),[dx,dy]=visibleOffset(g.id);return <g key={g.id}>{outline(g.id,x,y)}<text data-translate="no" className="control-kind" textAnchor="middle" x={(x+dx)*spread} y={y+dy+90}>{g.label}</text></g>})}
 {!ungrouped&&present(['up','down','left','right'])&&outline('dpad',dpad[0],dpad[1])}
 {!ungrouped&&present(['north','south','west','east'])&&outline('face',490,212)}
 {controls.filter(c=>!controls.some(a=>a.shape==='stick'&&stickClickTarget(a.id)===c.id)).map((c,index)=>{
  const [x,y]=position(c,index),id=group(c),[dx,dy]=visibleOffset(id);
  const axis=live?.sticks[c.id]??[0,0];
  const stick=c.shape==='stick', wide=!memberGroup(c.id)&&['trigger','shoulder','back','touch','small'].includes(c.shape??'');
  const press=stick?controls.find(a=>a.id===stickClickTarget(c.id)):undefined;
  const w=c.shape==='touch'?122:c.shape==='small'?70:112;

  return <g key={c.id} transform={`translate(${dx*spread} ${dy})`} data-drag-group={id} role="button" tabIndex={0} data-control={c.id} aria-label={c.name} aria-pressed={selected===c.id} className={'art-control modular-control '+((live?.buttons.includes(c.id)||(c.inputKind==='trigger'&&(live?.triggers[['R2','pad:rt'].includes(c.id)?1:0]??0)>.01)||(c.id==='Gyro'&&live?.gyro.some(v=>Math.abs(v)>0.01)))?'physically-down ':'')+(selected===c.id?'selected ':'')+(mapped.includes(c.id)?'mapped':'')+(interaction?(interaction.picked.includes(c.id)?' merge-picked':interaction.eligible.includes(c.id)?' merge-eligible':' merge-ineligible'):'')} onContextMenu={e=>{if(editable){e.preventDefault();e.stopPropagation();openMenu(memberGroup(c.id)?.id??c.id,e.clientX,e.clientY)}}} onPointerDown={e=>{if(!editing||interaction||e.button!==0)return;e.preventDefault();e.currentTarget.setPointerCapture(e.pointerId);drag.current={id,start:point(e),offset:[dx,dy],bounds:bounds(id),spread}}}
   onPointerMove={e=>{if(!editing||!drag.current)return;const d=drag.current,[px,py]=point(e);move(d.id,d.offset[0]+(px-d.start[0])/d.spread,d.offset[1]+py-d.start[1],d.bounds)}}
   onPointerUp={e=>{drag.current=null;if(e.currentTarget.hasPointerCapture(e.pointerId))e.currentTarget.releasePointerCapture(e.pointerId)}} onPointerCancel={()=>{drag.current=null}}
   onClick={()=>{if(!editing)onSelect(c.id);else{setFocused(c.id);window.dispatchEvent(new CustomEvent('freeinput:layout-select',{detail:{device:device?.id,scope,id:c.id}}))}}} onKeyDown={e=>{if(editable&&(e.key==='ContextMenu'||(e.shiftKey&&e.key==='F10'))){e.preventDefault();const rect=e.currentTarget.getBoundingClientRect();openMenu(memberGroup(c.id)?.id??c.id,rect.right,rect.top)}else if(editing&&(e.key==='Enter'||e.key===' ')){e.preventDefault();setFocused(c.id);window.dispatchEvent(new CustomEvent('freeinput:layout-select',{detail:{scope,id:c.id}}))}else if(editing&&!interaction&&e.key.startsWith('Arrow')){e.preventDefault();move(id,dx+(e.key==='ArrowRight'?5:e.key==='ArrowLeft'?-5:0),dy+(e.key==='ArrowDown'?5:e.key==='ArrowUp'?-5:0));}else if(!editing&&(e.key==='Enter'||e.key===' ')){e.preventDefault();onSelect(c.id)}}}>
   {editing&&!interaction&&(focused===c.id||(focused===id&&memberGroup(c.id)?.members[0]===c.id))&&<g className="layout-control-more" role="button" tabIndex={0} aria-label="控件操作" onPointerDown={e=>e.stopPropagation()} onClick={e=>{e.stopPropagation();const r=e.currentTarget.getBoundingClientRect();openMenu(memberGroup(c.id)?.id??c.id,r.right,r.top)}} onKeyDown={e=>{if(e.key==='Enter'||e.key===' '){e.preventDefault();e.stopPropagation();const r=e.currentTarget.getBoundingClientRect();openMenu(memberGroup(c.id)?.id??c.id,r.right,r.top)}}}><rect x={x+(stick?42:wide?w/2:24)} y={y-30} width="25" height="22" rx="6"/><text x={x+(stick?54.5:wide?w/2+12.5:36.5)} y={y-16} textAnchor="middle">⋯</text></g>}
   <title>{c.name+(mapped.includes(c.id)?' · 已映射':'')}</title>
   {stick?<><circle className="control-surface" cx={x} cy={y} r="54"/><circle className="stick-track" cx={x} cy={y} r="37"/><circle role={press?"button":undefined} tabIndex={press?0:undefined} data-control={press?.id} aria-label={press?.name} aria-pressed={selected===press?.id} onClick={e=>{if(press&&!editing){e.stopPropagation();onSelect(press.id)}}} onKeyDown={e=>{if(press&&!editing&&(e.key==="Enter"||e.key===" ")){e.stopPropagation();e.preventDefault();onSelect(press.id)}}} style={{fill:press&&live?.buttons.includes(press.id)?"var(--primary)":undefined}} className={"stick-cap "+(selected===press?.id?"selected":"")} cx={x+axis[0]*18} cy={y-axis[1]*18} r="27"/>{[[0,-49],[0,49],[-49,0],[49,0]].map(([dx,dy],i)=><path key={i} className="stick-tick" d={`M ${x+dx-3} ${y+dy} h 6`}/>)}</>:wide?<rect className="control-surface" x={x-w/2} y={y-(c.shape==='touch'?36:18)} width={w} height={c.shape==='touch'?72:36} rx={c.shape==='trigger'?12:9}/>:<circle className="control-surface" cx={x} cy={y} r="21"/>}

   <text data-translate={c.customLabel?"no":undefined} x={x} y={y-(wide?4:0)} className="control-label" dominantBaseline="central" textAnchor="middle" style={c.label.length>2?{'--control-font-size':Math.max(8,Math.min(15,(wide?w-12:stick?68:38)/c.label.length))+'px'} as React.CSSProperties:undefined}>{press?press.label:c.label.length>10?c.label.slice(0,9)+"…":c.label}</text>
   <text className="control-kind" x={x} y={y+(stick?43:c.shape==='touch'?26:wide?12:33)} textAnchor="middle">{c.id==='Gyro'?'运动':c.inputKind==='axis'?'轴':stick?(c.inputKind==='digital'?'键':press?'双轴 · 按键':'双轴'):c.shape==='trigger'?(c.inputKind==='digital'?'键':'轴'):c.shape==='touch'?'坐标':'键'}</text>
   {c.inputKind==='axis'&&<g aria-label={c.name+' 实时位置'}><path d={`M ${x-27} ${y+29} h 54`} stroke="var(--muted-foreground)" strokeWidth="2"/><circle cx={x+axis[0]*27} cy={y+29} r="4" fill="var(--primary)"/></g>}
   {c.shape==='touch'&&<TouchContacts touches={live?.touches} pad={c.id} x={x-w/2+6} y={y-30} width={w-12} height={60} radius={4}/>}
   {mapped.includes(c.id)&&<circle className="mapped-indicator" cx={x+(stick?45:wide?w/2-9:13)} cy={y-(stick?40:wide?11:13)} r="4"/>}
  </g>;
 })}
 </svg><div className="layout-caption"><span>{preset?preset.name:ungrouped?'通用 HID · 每个控件独立布局':sony?'对称摇杆布局':'非对称摇杆布局'}</span></div>
 </div>;
}


