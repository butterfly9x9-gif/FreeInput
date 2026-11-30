import {outputName} from "./outputName";
import {useRef,useState,useSyncExternalStore} from 'react';
import {padTargets,mouseTargets,keys,labelTarget} from './capabilities';
import {getInputSnapshot,subscribeInput} from './InputMonitor';
import {FlickSettings} from './FlickSettings';
import {ringDefaults,splitRing,constrainRingSector,type StickRing} from './stickRingModel';
import './stick-ring.css';
import {ringPoint as point,ringBand as band,ringMembers} from './stickRingGeometry';
export function StickRingEditor({value,device,input,output,onChange}:{value?:StickRing;device:string;input:string;output:string;onChange:(r:StickRing)=>void}){
 const r=value??ringDefaults(),[selected,setSelected]=useState(0),[preview,setPreview]=useState<[number,number]|null>(null);
 const index=Math.min(selected,r.sectors.length-1),s=r.sectors[index],svg=useRef<SVGSVGElement>(null),drag=useRef<'inner'|'outer'|'start'|'end'|'preview'|null>(null);
 const live=useSyncExternalStore(subscribeInput,getInputSnapshot),xy=preview??(live?.device===device?live.sticks[input]:undefined);
 const members=ringMembers(r,xy),active=(a:typeof s)=>members.includes(r.sectors.indexOf(a));
 const changeSector=(change:Partial<typeof s>)=>onChange(constrainRingSector(r,index,change));
 const setRadius=(kind:'inner'|'outer',v:number)=>onChange({...r,[kind]:Math.max(kind==='inner'?0:r.inner+1,Math.min(kind==='inner'?r.outer-1:100,Math.round(v)))});
 const move=(e:{clientX:number;clientY:number})=>{const p=svg.current!.createSVGPoint();p.x=e.clientX;p.y=e.clientY;const q=p.matrixTransform(svg.current!.getScreenCTM()!.inverse()),x=q.x-140,y=140-q.y,a=(Math.atan2(x,y)*180/Math.PI+360)%360;
 if(drag.current==='preview')setPreview([x/Math.max(100,Math.hypot(x,y)),y/Math.max(100,Math.hypot(x,y))]);
 else if(drag.current==='inner'||drag.current==='outer')setRadius(drag.current,Math.hypot(x,y));
 else if(drag.current){const fixed=s.center+(drag.current==='start'?1:-1)*s.width/2;const w=drag.current==='start'?(fixed-a+720)%360:(a-fixed+720)%360;changeSector({width:Math.max(2,w),center:(fixed+(drag.current==='start'?-1:1)*Math.max(2,w)/2+360)%360})}};
 const begin=(e:React.PointerEvent,kind:NonNullable<typeof drag.current>)=>{e.preventDefault();e.stopPropagation();drag.current=kind;svg.current!.setPointerCapture(e.pointerId);if(kind==='preview')move(e)};
 const end=()=>{drag.current=null;setPreview(null)};
 const targets=padTargets(output).filter(t=>['digital','stick','trigger'].includes(t.kind));
 return <div className="stick-ring-editor">
 <div><svg ref={svg} viewBox="0 0 280 280" aria-label="摇杆外环范围" onPointerDown={e=>begin(e,'preview')} onPointerMove={e=>drag.current&&move(e)} onPointerUp={end} onPointerCancel={end} onLostPointerCapture={end}>
 <circle cx="140" cy="140" r="100" fill="var(--background)" stroke="var(--border)"/>
 {r.sectors.map((a,i)=><path key={a.id} d={band(Math.max(.1,r.inner),r.outer,a.center,a.width)} fill={active(a)?'var(--primary)':'#6eaaa0'} fillOpacity={active(a)?.85:i===index?.5:.18} stroke={i===index?'var(--primary)':'var(--border)'} strokeWidth="2" onClick={()=>setSelected(i)}/>)}
 <circle cx="140" cy="140" r={r.inner} fill="none" stroke="var(--primary)" strokeDasharray="3 3"/>
 <text x="140" y="135" textAnchor="middle">原映射独立生效</text><text x="140" y="154" textAnchor="middle">外环 {r.inner}–{r.outer}%</text>
 {(['inner','outer'] as const).map((kind,i)=><g key={kind} role="slider" tabIndex={0} aria-label={kind==='inner'?'外环内边界':'外环外边界'} aria-valuenow={r[kind]} aria-valuemin={0} aria-valuemax={100} onKeyDown={e=>{if(e.key.startsWith('Arrow')){e.preventDefault();setRadius(kind,r[kind]+(['ArrowUp','ArrowRight'].includes(e.key)?1:-1))}}} onPointerDown={e=>begin(e,kind)}><circle cx={140+r[kind]} cy="140" r="13" fill="transparent"/><circle cx={140+r[kind]} cy="140" r="6" fill={i?'var(--foreground)':'var(--primary)'}/></g>)}
 {s.width<360&&(['start','end'] as const).map((kind,i)=>{const p=point(s.center+(i?1:-1)*s.width/2,(r.inner+r.outer)/2);return <circle key={kind} cx={p[0]} cy={p[1]} r="9" fill="var(--foreground)" stroke="var(--background)" onPointerDown={e=>begin(e,kind)}/>})}
 {xy&&<circle cx={140+xy[0]*100} cy={140-xy[1]*100} r="5" fill="var(--foreground)" pointerEvents="none"/>}
 </svg><p className="hint">拖动右侧圆点调整内外边界；分区边缘的白点调整方向范围。按住圆盘试推，也可操作实体摇杆。</p><output aria-live="polite">{r.sectors.filter(active).map(a=>a.target?labelTarget(a.target,output):'未映射').join(' ＋ ')||'外环未触发'}</output></div>
 <div className="ring-fields"><label><input type="checkbox" checked={r.enabled} onChange={e=>onChange({...r,enabled:e.target.checked})}/> 启用外环额外映射</label>
 <p className="hint">摇杆到摇杆时，外环起点与原映射的满幅边界（外死区起点）联动。方向按键的外边界可单独调整。退出区域、回中或断开时释放外环输出。</p>
 {(['inner','outer'] as const).map(kind=><label key={kind}>{kind==='inner'?'外环起点':'外环终点'} · {r[kind]}%<input aria-label={kind==='inner'?'外环起点':'外环终点'} type="range" min={kind==='inner'?0:r.inner+1} max={kind==='inner'?r.outer-1:100} value={r[kind]} onChange={e=>setRadius(kind,+e.target.value)}/></label>)}
 <div className="ring-sector-tabs">{r.sectors.map((a,i)=><button key={a.id} aria-pressed={i===index} onClick={()=>setSelected(i)}>区域 {i+1} · {a.target?labelTarget(a.target,output):'未映射'}</button>)}<button disabled={r.sectors.length>=16||s.width<4} onClick={()=>{onChange(splitRing(r,index));setSelected(index+1)}}>＋ 分区</button></div>
 <div className="ring-numbers"><label>中心方向 °<input type="number" min="0" max="360" value={Math.round(s.center)} onChange={e=>Number.isFinite(e.target.valueAsNumber)&&changeSector({center:Math.max(0,Math.min(360,e.target.valueAsNumber))})}/></label><label>方向范围 °<input type="number" min="2" max="360" value={Math.round(s.width)} onChange={e=>Number.isFinite(e.target.valueAsNumber)&&changeSector({width:Math.max(2,Math.min(360,e.target.valueAsNumber))})}/></label></div>
 <small>360° 表示整个外环；分区不可重叠；添加分区会平分当前区域。</small>
 <label>外环输出<select aria-label="外环输出" value={s.target} onChange={e=>changeSector({target:e.target.value})}><option value="">未映射</option><optgroup label={outputName(output)}>{targets.map(t=><option key={t.id} value={t.id}>{t.label}</option>)}</optgroup><optgroup label="键盘">{keys.map(k=><option key={k} value={'key:'+k}>{k}</option>)}</optgroup><optgroup label="鼠标按键">{mouseTargets.filter(t=>t.kind==='digital').map(t=><option key={t.id} value={t.id}>{t.label}</option>)}</optgroup><optgroup label="转向"><option value="mouse:flick">FlickStick</option><option value="mouse:snap">单 Flick</option></optgroup></select></label>
 {r.sectors.length>1&&<button onClick={()=>{onChange({...r,sectors:r.sectors.filter((_,i)=>i!==index)});setSelected(0)}}>删除此分区</button>}
 <p className="hint">轴输出保留原摇杆幅度与方向，扳机输出使用径向幅度。同一轴上外环优先，离开后恢复原映射。Flick 使用共享的 360° counts；退出区域会取消剩余转向。</p>
 {r.sectors.some(a=>['mouse:flick','mouse:snap'].includes(a.target))&&<FlickSettings value={r.flickTuning} onChange={t=>onChange({...r,flickTuning:t})}/>}
 <small>更改已写入草稿，点击“保存并编译”后应用。</small>
 </div></div>;
}
