import {CapabilityNotice} from './CapabilityNotice';
import {TouchContacts} from './TouchContacts';
import {subscribeInput,getInputSnapshot} from './InputMonitor';
import {useEffect,useRef,useState,useSyncExternalStore} from 'react';
import type {Workspace} from './state';
import {devices,type TouchRegion} from './model';
import {Section} from './controls';
import {Button} from '@/components/ui/button';
import {Switch} from '@/components/ui/switch';
import {TouchTargetPicker,TouchTargetCapture} from './TouchTargetPicker';
import './touch.css';
import {overlaps,freeRect} from './touchGeometry';
import {TouchMotionSettings} from './TouchMotionSettings';
import {supportsTouch} from './AimSettings';
import {labelTarget} from './capabilities';
const modes:Record<string,string>={contact:'接触',click:'按压',mouse:'鼠标移动',stick:'摇杆移动',flick:'FlickStick',directional:'方向性滑动'};
const uid=()=>crypto.randomUUID();
export function TouchEditor({ws}:{ws:Workspace}){
 const current=useSyncExternalStore(subscribeInput,getInputSnapshot);
 const live=current?.device===ws.selectedDevice?current:null;
 const touchCapable=!!ws.selectedDevice&&!!devices.find(d=>d.id===ws.selectedDevice)?.touch;
 const [notice,setNotice]=useState('');
 const regions=ws.draft.touchRegions??[];
 const [selected,setSelected]=useState(''),[actionId,setAction]=useState('');
 const [testing,setTesting]=useState(false);
 const [captureDirection,setCaptureDirection]=useState('up');
 useEffect(()=>setTesting(false),[selected,actionId]);
 const canvas=useRef<SVGSVGElement>(null);
 const drag=useRef<{id:string;start:[number,number];rect:TouchRegion['rect'];mode:'move'|'resize'}|null>(null);
 const region=regions.find(r=>r.id===selected),action=region?.actions.find(a=>a.id===actionId);
 const point=(e:React.PointerEvent)=>{const b=canvas.current!.getBoundingClientRect();return [Math.max(0,Math.min(1,(e.clientX-b.left)/b.width)),Math.max(0,Math.min(1,(e.clientY-b.top)/b.height))] as [number,number]};
 const allowed=(rect:TouchRegion['rect'],id?:string)=>ws.draft.touchAllowOverlap||!regions.some(r=>r.id!==id&&overlaps(rect,r.rect));
 const setRect=(id:string,rect:TouchRegion['rect'])=>{if(!allowed(rect,id)){setNotice('区域不能重叠。可调整范围，或打开“允许区域重叠”。');return;}setNotice('');ws.edit(d=>{const r=d.touchRegions?.find(r=>r.id===id);if(r)r.rect=rect})};
 const editRegion=(fn:(r:TouchRegion)=>void)=>ws.edit(d=>{const r=d.touchRegions?.find(r=>r.id===selected);if(r)fn(r)});
 const editAction=(fn:(a:NonNullable<typeof action>)=>void)=>editRegion(r=>{const a=r.actions.find(a=>a.id===actionId);if(a)fn(a)});
 const addRegion=(rect:TouchRegion['rect'])=>{if(!allowed(rect)){setNotice('此位置与已有区域重叠，请调整已有区域。');return '';}setNotice('');const id=uid();ws.edit(d=>{d.touchRegions??=[];d.touchRegions.push({id,name:`区域 ${d.touchRegions.length+1}`,rect,actions:[]})});setSelected(id);setAction('');return id};
 const field=(label:string,value:number,onChange:(n:number)=>void,min=0,max=100000,step=.01)=><label className="touch-number">{label}<input aria-label={label} type="number" min={min} max={max} step={step} value={Number(value.toFixed(3))}  onChange={e=>{const n=e.currentTarget.valueAsNumber;if(Number.isFinite(n))onChange(Math.min(max,Math.max(min,n)))}}/></label>;
 return <>{!touchCapable&&<CapabilityNotice>当前来源未声明触摸板能力，配置保留；请选择支持触摸板的来源。</CapabilityNotice>}<div className="two-column touch-editor"><Section title="区域与行为" description="添加区域并拖动调整，为每个区域添加独立行为。">
 <div className="touch-tools" role="group" aria-label="触摸板模式">{['关闭','穿透','区域映射'].map((label,i)=><Button key={label} variant="outline" aria-pressed={i===(ws.draft.touchPassthrough?1:ws.draft.touch?2:0)} disabled={i>0&&(!touchCapable||(i===1&&!supportsTouch(ws.draft.output)))} onClick={()=>ws.edit(d=>{d.touchConfigured=true;d.touchPassthrough=i===1;d.touch=i===2})}>{label}</Button>)}</div>
 <p className="hint">穿透与区域映射互斥，切换不会删除已编辑的区域和行为。</p>
 <label className="row">允许区域重叠<Switch aria-label="允许区域重叠" checked={ws.draft.touchAllowOverlap??false} onCheckedChange={v=>{if(!v&&regions.some((r,i)=>regions.some((b,j)=>j<i&&overlaps(r.rect,b.rect)))){setNotice('请先调整已有重叠区域，再关闭叠加。');return;}setNotice('');ws.edit(d=>{d.touchAllowOverlap=v})}}/></label>
 <div className="touch-tools"><Button variant="outline" onClick={()=>{const r=ws.draft.touchAllowOverlap?[.1,.1,.35,.65] as TouchRegion['rect']:freeRect(regions);if(r)addRegion(r);else setNotice('没有足够的空白区域，请缩小已有区域或开启叠加。')}}>添加区域</Button></div>
 <svg ref={canvas} viewBox="0 0 600 300" preserveAspectRatio="none" style={{width:'100%',background:'var(--canvas)',border:'1px solid var(--border)',borderRadius:18,margin:'20px 0',touchAction:'none',userSelect:'none'}} aria-label="触摸区域编辑画布"
 onPointerMove={e=>{const v=drag.current;if(!v)return;e.preventDefault();const p=point(e),dx=p[0]-v.start[0],dy=p[1]-v.start[1];const [x,y,w,h]=v.rect;setRect(v.id,v.mode==='move'?[Math.max(0,Math.min(1-w,x+dx)),Math.max(0,Math.min(1-h,y+dy)),w,h]:[x,y,Math.max(.01,Math.min(1-x,w+dx)),Math.max(.01,Math.min(1-y,h+dy))])}}
 onPointerUp={e=>{drag.current=null;if(e.currentTarget.hasPointerCapture(e.pointerId))e.currentTarget.releasePointerCapture(e.pointerId)}} onPointerCancel={()=>{drag.current=null}} onLostPointerCapture={()=>{drag.current=null}} onDragStart={e=>e.preventDefault()}>
 {[...regions].sort((a,b)=>Number(a.id===selected)-Number(b.id===selected)).map(r=><g key={r.id}><rect x={r.rect[0]*600} y={r.rect[1]*300} width={r.rect[2]*600} height={r.rect[3]*300} rx={9} fillOpacity={r.id===selected?.24:.1} fill={r.id===selected?'var(--accent)':'var(--muted)'} stroke={r.id===selected?'var(--primary)':'var(--input)'} strokeWidth={2} onPointerDown={e=>{if(e.button!==0)return;e.preventDefault();e.stopPropagation();setSelected(r.id);setAction('');drag.current={id:r.id,start:point(e),rect:[...r.rect],mode:'move'};canvas.current!.setPointerCapture(e.pointerId)}}/><text x={r.rect[0]*600+10} y={r.rect[1]*300+23} fill="var(--foreground)" fontSize={14} pointerEvents="none">{r.name}</text><rect x={(r.rect[0]+r.rect[2])*600-12} y={(r.rect[1]+r.rect[3])*300-12} width={12} height={12} fill="var(--primary)" onPointerDown={e=>{if(e.button!==0)return;e.preventDefault();e.stopPropagation();setSelected(r.id);drag.current={id:r.id,start:point(e),rect:[...r.rect],mode:'resize'};canvas.current!.setPointerCapture(e.pointerId)}}/></g>)}
 <TouchContacts touches={live?.touches} pad="Touch" width={600} height={300} radius={7}/>
 </svg>
 {action&&['stick','flick'].includes(action.mode)&&<div className="touch-preview-legend">{!(action.mode==='flick'&&(action.flickMode??(action.minimumSpeed>0?'speed':'stick'))==='speed')&&<span><i className="origin"/> 落点区域</span>}<span><i className="neutral"/> {action.mode==='flick'&&action.flickMode==='speed'?'起步保护区':'落点静止区'}</span>{!(action.mode==='flick'&&(action.flickMode??(action.minimumSpeed>0?'speed':'stick'))==='speed')&&<span><i className="full"/> 满幅范围</span>}<Button variant="outline" aria-pressed={testing} onClick={()=>setTesting(!testing)}>{testing?'结束试拖':'试拖预览'}</Button></div>}
 <p className="hint">拖动调整位置，右下角调整大小。默认禁止重叠；开启后多个区域可同时响应，半透明叠加显示，点击下方名称可选中被覆盖的区域。</p>{notice&&<p role="status" className="touch-notice">{notice}</p>}
 {regions.map(r=><Button variant="outline" className="touch-region-chip" key={r.id} aria-pressed={selected===r.id} onClick={()=>{setSelected(r.id);setAction('')}}>{r.name} · {r.actions.length} 个行为</Button>)}
 {region&&<div className="touch-region-settings"><label className="touch-name">区域名称<input aria-label="区域名称" value={region.name} onChange={e=>editRegion(r=>{r.name=e.target.value})}/></label>{(['左侧位置（%）','顶部位置（%）','宽度（%）','高度（%）'] as const).map((label,i)=>field(label,region.rect[i]*100,n=>{const rect=[...region.rect] as TouchRegion['rect'];rect[i]=n/100;rect[2]=Math.min(rect[2],1-rect[0]);rect[3]=Math.min(rect[3],1-rect[1]);setRect(region.id,rect)},i<2?0:1,i<2?99:100,.1))}<Button variant="outline" onClick={()=>{ws.edit(d=>{d.touchRegions=d.touchRegions?.filter(r=>r.id!==selected)});setSelected('')}}>删除区域</Button></div>}
 </Section><Section title="区域输出" value={region?<span translate="no">{region.name}</span>:'选择一个区域'}>
 {region?<><p className="hint">{ws.draft.touch?'区域行为已启用':'区域行为尚未启用，可先完成设置。'}</p><Button variant="outline" onClick={()=>{const id=uid();editRegion(r=>r.actions.push({id,mode:'contact',target:'mouse:left',gain:1000,radius:.15,minimumSpeed:1,swipeDistance:.12,geometry:'floating_edge',centerSize:.1,flickMode:'speed'}));setAction(id)}}>添加行为</Button>
 {region.actions.map(a=><Button variant="outline" key={a.id} className="touch-action-chip" aria-pressed={a.id===actionId} onClick={()=>setAction(a.id)}>{modes[a.mode]??'方向性滑动'}{a.mode==='directional'?'':` → ${labelTarget(a.target,ws.draft.output)}`}</Button>)}
 {action&&<div className="touch-action-settings"><label>行为<select aria-label="触摸区域行为" value={action.mode.startsWith('swipe_')?'directional':action.mode} onChange={e=>{const mode=e.target.value;editAction(a=>{a.mode=mode;a.outside=mode==='stick'?'hold':mode==='flick'?'stop':'continue';if(mode==='directional')a.directions??={};a.target=mode==='stick'?'pad:left-stick':mode==='mouse'?'mouse:move':mode==='flick'?'mouse:flick':'mouse:left'})}}>{Object.entries(modes).map(([v,l])=><option key={v} value={v}>{l}</option>)}</select></label>
 {!['contact','click'].includes(action.mode)&&<><label>区域外行为<select aria-label="区域外行为" value={action.mode==='stick'&&action.outside==='continue'?'hold':action.outside??(action.mode==='stick'?'hold':action.mode==='flick'?'stop':'continue')} onChange={e=>editAction(a=>{a.outside=e.target.value as typeof a.outside})}><option value="hold">区域外保持 · 沿边界跟随</option>{action.mode!=='stick'&&<option value="continue">区域外持续 · 继续跟随手指</option>}<option value="stop">区域外停止 · 返回区域后重新响应</option></select></label>
 <p className="hint">保持模式只限制越界方向，沿边缘滑动仍会响应；回到区域内后继续跟随。</p></>}
 {(action.mode==='directional'||action.mode.startsWith('swipe_'))&&<div>{['up','right','down','left'].map((dir,i)=><label key={dir}>{['向上','向右','向下','向左'][i]}<TouchTargetPicker kind="digital" output={ws.draft.output} value={action.directions?.[dir]??(action.mode==='swipe_'+dir?action.target:'')} onSelect={v=>editAction(a=>{if(a.mode.startsWith('swipe_'))a.directions={...a.directions,[a.mode.slice(6)]:a.target};a.mode='directional';a.directions={...a.directions,[dir]:v}})}/><Button variant="outline" onClick={()=>editAction(a=>{if(a.mode.startsWith('swipe_'))a.directions={[a.mode.slice(6)]:a.target};a.mode='directional';delete a.directions?.[dir]})}>清除{['上','右','下','左'][i]}方向</Button></label>)}</div>}
 {action.mode==='mouse'&&<>
 <label>移动量<select aria-label="鼠标移动量方式" value={action.mouseMode??'counts'} onChange={e=>editAction(a=>{a.mouseMode=e.target.value as typeof a.mouseMode;a.mouseAmount=a.mouseMode==='turns'?25:a.gain*region.rect[2]})}><option value="counts">跨区域移动 count</option><option value="turns">共用 360° count 的比例</option></select></label>
 <label>参考跨度<select value={action.mouseSpan??'horizontal'} onChange={e=>editAction(a=>{a.mouseSpan=e.target.value as typeof a.mouseSpan;a.mouseMode??='counts';a.mouseAmount??=a.gain*region.rect[a.mouseSpan==='vertical'?3:2]})}><option value="horizontal">区域左边缘 → 右边缘</option><option value="vertical">区域上边缘 → 下边缘</option></select></label>
 {field(action.mouseMode==='turns'?'跨区域转圈比例（%）':'跨区域移动 count',action.mouseAmount??action.gain*region.rect[(action.mouseSpan??'horizontal')==='horizontal'?2:3],n=>editAction(a=>{a.mouseMode??='counts';a.mouseAmount=n}),.01,10000000)}
 {action.mouseMode==='turns'&&field('360° count（与陀螺仪共享）',ws.draft.counts360,n=>ws.edit(d=>{d.counts360=n}),1,10000000,1)}
 <p className="hint">所选跨度决定两轴共同的移动比例。25% 表示跨完整区域转 ¼ 圈，250% 表示 2.5 圈；反向滑动反向移动。</p>
 </>}
 {action.mode==='flick'?field('360° count（与陀螺仪共享）',ws.draft.counts360,n=>ws.edit(d=>{d.counts360=n}),1,10000000,1):null}
 {['stick','flick'].includes(action.mode)&&<TouchMotionSettings key={region.id+action.id} region={region} action={action} edit={editAction} canvas={canvas.current} testing={testing}/>}
 {(action.mode==='directional'||action.mode.startsWith('swipe_'))&&field('滑动触发距离',action.swipeDistance,n=>editAction(a=>{a.swipeDistance=n}),.01,1)}
 {!['mouse','flick','directional'].includes(action.mode)&&!action.mode.startsWith('swipe_')&&<TouchTargetPicker kind={action.mode==='stick'?'stick':'digital'} output={ws.draft.output} value={action.target} onSelect={v=>editAction(a=>{a.target=v})}/>}
 <div className="touch-action-toolbar">
 {(action.mode==='directional'||action.mode.startsWith('swipe_'))&&<select aria-label="录入方向" value={captureDirection} onChange={e=>setCaptureDirection(e.target.value)}>{['up','right','down','left'].map((dir,i)=><option key={dir} value={dir}>{['向上','向右','向下','向左'][i]}</option>)}</select>}
 {!['mouse','flick'].includes(action.mode)&&<TouchTargetCapture key={action.id+action.mode+captureDirection} kind={action.mode==='stick'?'stick':'digital'} output={ws.draft.output} onSelect={v=>editAction(a=>{if(a.mode==='directional'||a.mode.startsWith('swipe_')){if(a.mode.startsWith('swipe_'))a.directions={...a.directions,[a.mode.slice(6)]:a.target};a.mode='directional';a.directions={...a.directions,[captureDirection]:v}}else a.target=v})}/>}
 <Button variant="outline" onClick={()=>{editRegion(r=>{r.actions=r.actions.filter(a=>a.id!==actionId)});setAction('')}}>删除行为</Button></div></div>}
 </>:<p className="hint">在左侧添加或选择区域。编辑自动进入当前草稿，使用下方保存并编译。</p>}
 </Section></div></>
}
