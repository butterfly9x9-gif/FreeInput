import {useRef,useId} from 'react';
import type {PointerEvent} from 'react';
import {physical,effective,scalarBands,type Deadzone,type Region} from './regionGeometry';
import {ringBand,ringPoint} from './stickRingGeometry';
import './mapping-region-visual.css';
type Other<T>={id:string;label:string;value:T};
// All drag values are converted back to effective travel before being saved.
export function MappingRegionVisual({value,deadzone,onChange,others=[],onSelect,limits=[-1,1,-1,1]}:{value:Region;deadzone:Deadzone;onChange:(v:Region)=>void;others?:Other<Region>[];onSelect?:(id:string)=>void;limits?:number[]}){
 const svg=useRef<SVGSVGElement>(null),drag=useRef<string|null>(null),clip=useId();
 const radius=(v:number)=>deadzone.inner+(deadzone.outer-deadzone.inner)*v/100;
 const path=(v:Region)=>ringBand(Math.max(.01,radius(v.inner)),radius(v.outer),v.center,v.width);
 function move(e:PointerEvent<SVGSVGElement>){if(!drag.current||!svg.current)return;const point=new DOMPoint(e.clientX,e.clientY).matrixTransform(svg.current.getScreenCTM()!.inverse());const x=point.x-140,y=point.y-140;const r=Math.round(effective(Math.hypot(x,y),deadzone)),a=(Math.atan2(x,-y)*180/Math.PI+360)%360;
 if(drag.current==='inner')onChange({...value,inner:Math.min(value.outer-1,r)});
 if(drag.current==='outer')onChange({...value,outer:Math.max(value.inner+1,r)});
 if(drag.current==='center')onChange({...value,center:Math.round(a)});
 if(drag.current==='width'){const delta=((a-value.center+540)%360)-180;onChange({...value,width:Math.max(1,Math.min(360,Math.round(Math.abs(delta)*2)))});}
 }
 const handle=(key:string,a:number,r:number,label:string)=>{const [cx,cy]=ringPoint(a,r);return <circle className="region-handle" key={key} cx={cx} cy={cy} r={6} role="slider" tabIndex={0} aria-label={label} aria-valuenow={value[key as keyof Region]} aria-valuemin={0} aria-valuemax={key==='width'||key==='center'?360:100} onPointerDown={e=>{e.preventDefault();e.stopPropagation();drag.current=key;svg.current?.setPointerCapture(e.pointerId)}} onKeyDown={e=>{if(!['ArrowLeft','ArrowRight','ArrowUp','ArrowDown'].includes(e.key))return;e.preventDefault();const step=e.key==='ArrowLeft'||e.key==='ArrowDown'?-1:1;const next={...value,[key]:value[key as keyof Region]+step};next.inner=Math.max(0,Math.min(next.outer-1,next.inner));next.outer=Math.min(100,Math.max(next.inner+1,next.outer));next.width=Math.max(1,Math.min(360,next.width));next.center=(next.center+360)%360;onChange(next)}}><title>{label}</title></circle>};
 return <div className="mapping-region-visual"><svg ref={svg} viewBox="0 0 280 280" onPointerMove={move} onPointerUp={()=>drag.current=null} onPointerCancel={()=>drag.current=null} onLostPointerCapture={()=>drag.current=null}>
 <defs><clipPath id={clip}><rect x={140+limits[0]*100} y={140-limits[3]*100} width={(limits[1]-limits[0])*100} height={(limits[3]-limits[2])*100}/></clipPath></defs>
 <circle cx="140" cy="140" r="100" className="region-unreachable"/><g clipPath={`url(#${clip})`}><circle cx="140" cy="140" r="100" className="region-dead"/><circle cx="140" cy="140" r={deadzone.outer} className="region-travel"/>
 {others.map(o=><path key={o.id} d={path(o.value)} className="region-other" onClick={()=>onSelect?.(o.id)}><title>{o.label}</title></path>)}
 <path d={path(value)} className="region-selected"/><circle cx="140" cy="140" r={deadzone.inner} className="region-dead"/>
 <path d="M40 140H240 M140 40V240" className="region-grid"/>
 </g>
 {handle('inner',value.center,radius(value.inner),'区域起点')}{handle('outer',value.center,radius(value.outer),'区域终点')}
 {value.width<360&&<>{handle('center',value.center,116,'中心方向')}{handle('width',value.center+value.width/2,116,'方向宽度')}</>}
 </svg><p className="hint">拖动端点调整区域，数值与图形同步。</p><p className="hint">暗色中心为死区；暗色外沿为满幅区。绿色为当前映射。</p></div>;
}
export function AxisRegionVisual({start,end,unipolar,deadzone,onChange,others=[],onSelect}:{start:number;end:number;unipolar:boolean;deadzone:Deadzone;onChange:(start:number,end:number)=>void;others?:Other<{start:number;end:number}>[];onSelect?:(id:string)=>void}){
 const svg=useRef<SVGSVGElement>(null),drag=useRef<'start'|'end'|null>(null);const min=unipolar?0:-100;
 const pos=(v:number)=>24+(v-min)/(100-min)*452;
 const endpoint=(v:number,other:number)=>v===0?(other<0?-deadzone.inner:deadzone.inner):physical(v,deadzone);
 const bands=(a:number,b:number,cls:string,id?:string)=>scalarBands(a,b,deadzone).map(([lo,hi],i)=><rect key={`${id}-${i}`} x={pos(lo)} y={40} width={pos(hi)-pos(lo)} height={16} rx={4} className={cls} onClick={()=>id&&onSelect?.(id)}/>);
 function move(e:PointerEvent<SVGSVGElement>){if(!drag.current||!svg.current)return;const p=new DOMPoint(e.clientX,e.clientY).matrixTransform(svg.current.getScreenCTM()!.inverse());const raw=min+(p.x-24)/452*(100-min);const v=Math.round(effective(Math.max(min,Math.min(100,raw)),deadzone));if(drag.current==='start'&&v!==end)onChange(v,end);if(drag.current==='end'&&v!==start)onChange(start,v)}
 return <div className="axis-region-visual"><svg ref={svg} viewBox="0 0 500 90" onPointerMove={move} onPointerUp={()=>drag.current=null} onPointerCancel={()=>drag.current=null} onLostPointerCapture={()=>drag.current=null}>
 <rect x="24" y="40" width="452" height="16" rx="4" className="region-dead"/>{bands(min,100,'region-travel')}{others.map(o=><g key={o.id}><title>{o.label}</title>{bands(o.value.start,o.value.end,'region-other',o.id)}</g>)}{bands(start,end,'region-selected')}
 {[['start',start,end],['end',end,start]].map(([key,v,o])=><circle key={key} className="region-handle" cx={pos(endpoint(Number(v),Number(o)))} cy="48" r="8" onPointerDown={e=>{e.preventDefault();drag.current=key as 'start'|'end';svg.current?.setPointerCapture(e.pointerId)}}><title>{key==='start'?'范围起点':'范围终点'}</title></circle>)}
 <text x={pos(min)} y="80" textAnchor="middle">{min}%</text>{!unipolar&&<text x={pos(0)} y="80" textAnchor="middle">0%</text>}<text x={pos(100)} y="80" textAnchor="middle">100%</text>
 </svg><p className="hint">拖动端点调整区域，数值与图形同步。</p><p className="hint">暗色中心为死区；暗色外沿为满幅区。绿色为当前映射。</p></div>;
}
