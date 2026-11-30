import {isFieldsetDisabled,useFieldsetDisabled} from '@/components/ui/fieldset-disabled';
import {CurveBend} from './CurveBend';
import {applyIntervalBend} from './responseCurve';
import {accelerationResponse} from './accelerationCurve';
import {useEffect,useRef,useState} from 'react';
import {RotateCcw} from 'lucide-react';
import {Button} from '@/components/ui/button';
import {Section,NumberField} from './controls';
import type {AimSettings} from './AimSettings';
// Normalized coordinates share the exact piecewise interpolation used by Core.
export function accelerationPoint(a:AimSettings):[number,number]{
 return a.accelPoint??[.5,a.curve==='Convex'?.5**a.curveStrength:a.curve==='Concave'?1-.5**a.curveStrength:.5];
}
export function GyroAcceleration({value:a,onChange}:{value:AimSettings;onChange:(a:AimSettings)=>void}){
 const {ref:curveRef,disabled}=useFieldsetDisabled<SVGSVGElement>();
 const drag=useRef<{id:string;max:number;top:number}|null>(null),[selected,setSelected]=useState('shape');
 useEffect(()=>{if(disabled)drag.current=null},[disabled]);
 const max=drag.current?.max??Math.min(2000,Math.max(240,a.accelMax*1.15)),top=drag.current?.top??Math.max(2,Math.ceil(a.accelGain));
 const px=(v:number)=>35+v/max*350,py=(g:number)=>295-(g-1)/(top-1)*270;
 const [mx,my]=accelerationPoint(a),mid=a.accelMin+mx*(a.accelMax-a.accelMin),midGain=1+my*(a.accelGain-1);
 const move=(id:string,v:number,g:number)=>{
  if(isFieldsetDisabled(curveRef.current))return;
  const n={...a};v=Math.max(0,Math.min(2000,v));g=Math.max(1,Math.min(16,g));
  if(id==='start')n.accelMin=Math.min(a.accelMax-1,v);
  if(id==='end'){n.accelMax=Math.max(a.accelMin+1,v);n.accelGain=g;}
  if(id==='shape'){n.accelPoint=[Math.max(.01,Math.min(.99,(v-a.accelMin)/(a.accelMax-a.accelMin))),Math.max(0,Math.min(1,(g-1)/Math.max(.001,a.accelGain-1)))];n.curve='Linear';}
  onChange(n);
 };
 const gain=(x:number)=>accelerationResponse(a,x);
 const handles: [string,number,number][]=[['start',a.accelMin,1],...(a.accelPoint?[['shape',mid,midGain] as [string,number,number]]:[]),['end',a.accelMax,a.accelGain]];
 return <div className="stick-output-editor gyro-curve-editor"><Section eyebrow="ACCELERATION" title="加速响应曲线" description="拖动节点调整角速度和倍率。中间节点可左右、上下移动；起点之前为 1×，终点之后保持最大倍率。" action={<Button variant="outline" onClick={()=>onChange({...a,curve:'Linear',accelPoint:undefined,accelBends:undefined,accelSmooth:false,accelBoundarySmooth:false})}><RotateCcw data-icon="inline-start"/>还原线性</Button>}>
  <div className="curve-wrap"><span className="axis-y">加速倍率</span><svg ref={curveRef} viewBox="0 0 420 340" aria-label="陀螺仪加速曲线" onPointerMove={e=>{if(isFieldsetDisabled(e.currentTarget)){drag.current=null;return}if(!drag.current)return;const p=e.currentTarget.createSVGPoint();p.x=e.clientX;p.y=e.clientY;const q=p.matrixTransform(e.currentTarget.getScreenCTM()!.inverse());move(drag.current.id,(q.x-35)/350*max,1+(295-q.y)/270*(top-1))}} onPointerUp={()=>{drag.current=null}} onPointerCancel={()=>{drag.current=null}}>
   {[0,.25,.5,.75,1].map(v=><g key={v}><path d={`M35 ${295-v*270}H385 M${35+v*350} 25V295`} stroke="var(--border)"/><text x="31" y={299-v*270} textAnchor="end" fill="var(--muted-foreground)" fontSize="10">{(1+v*(top-1)).toFixed(1)}×</text></g>)}
   <path d={`M${px(a.accelMin)} 295L${px(a.accelMax)} ${py(a.accelGain)}`} stroke="var(--muted-foreground)" strokeDasharray="4 6" opacity=".4"/>
   <path d={`M35 295 L${px(a.accelMin)} 295 `+Array.from({length:101},(_,i)=>`L${px(a.accelMin+i/100*(a.accelMax-a.accelMin))} ${py(1+gain(i/100)*(a.accelGain-1))}`).join(' ')+` L385 ${py(a.accelGain)}`} fill="none" stroke="var(--primary)" strokeWidth="3"/>
   {handles.map(([id,x,y])=><circle key={id} role="slider" tabIndex={disabled?-1:0} aria-disabled={disabled||undefined} aria-label={'加速曲线 '+(id==='start'?'起点':id==='end'?'终点':'中间控制点')} aria-valuenow={x} cx={px(x)} cy={py(y)} r={selected===id?8:6} fill={selected===id?'var(--primary)':'var(--card)'} stroke="var(--primary)" strokeWidth="2" onFocus={e=>{if(!isFieldsetDisabled(e.currentTarget))setSelected(id)}} onPointerDown={e=>{if(isFieldsetDisabled(e.currentTarget))return;setSelected(id);drag.current={id,max,top};e.currentTarget.setPointerCapture(e.pointerId)}} onKeyDown={e=>{if(isFieldsetDisabled(e.currentTarget))return;if(e.key.startsWith('Arrow')){e.preventDefault();move(id,x+(e.key==='ArrowLeft'?-1:e.key==='ArrowRight'?1:0),y+(e.key==='ArrowUp'?.05:e.key==='ArrowDown'?-.05:0))}}}/>)}
   <text x="35" y="320" fill="var(--muted-foreground)" fontSize="11">起点 {a.accelMin.toFixed(0)}°/s</text><text x="385" y="320" textAnchor="end" fill="var(--muted-foreground)" fontSize="11">终点 {a.accelMax.toFixed(0)}°/s</text>
  </svg><span className="axis-x">输入角速度</span></div>
  {!a.accelPoint&&<Button variant="outline" onClick={()=>onChange({...a,curve:'Linear',accelPoint:[.5,.5],accelSmooth:!!a.accelBoundarySmooth,accelBends:[0,0]})}>添加中间节点</Button>}
  <div className="curve-smooth-action"><Button variant="outline" disabled={disabled} aria-pressed={!!a.accelBoundarySmooth} onClick={()=>onChange({...a,accelSmooth:!!a.accelPoint&&!a.accelBoundarySmooth,accelBoundarySmooth:!a.accelBoundarySmooth})}>{a.accelBoundarySmooth?'取消平滑相接':'自动平滑相接'}</Button><p className="hint">让加速起点、终点与两侧水平段平滑相接，形成 S 曲线；已有中间节点也一并平滑，位置保持不变。</p></div>
  {a.accelPoint&&<><CurveBend labels={['起点','中间控制点','终点']} bends={a.accelBends??[0,0]} onChange={(start,end,v)=>{const points=applyIntervalBend([{x:0,y:0,bend:a.accelBends?.[0]},{x:mx,y:my,bend:a.accelBends?.[1]},{x:1,y:1}],start,end,v);onChange({...a,curve:'Linear',accelSmooth:false,accelBoundarySmooth:false,accelBends:[points[0].bend??0,points[1].bend??0]})}}/>
  <div className="aim-fields"><NumberField label="中间节点角速度" value={Math.round(mid*10)/10} min={a.accelMin+(a.accelMax-a.accelMin)*.01} max={a.accelMax-(a.accelMax-a.accelMin)*.01} unit="°/s" onChange={v=>move('shape',v,midGain)}/><NumberField label="中间节点倍率" value={Math.round(midGain*100)/100} min={1} max={a.accelGain} step={.01} unit="倍" onChange={v=>move('shape',mid,v)}/></div>
 </>}
 </Section></div>;
}
