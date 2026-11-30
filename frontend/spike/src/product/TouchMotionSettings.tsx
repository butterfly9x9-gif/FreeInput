import {createPortal} from 'react-dom';
import {useEffect,useState} from 'react';
import type {TouchRegion} from './model';
import {FlickSettings} from './FlickSettings';
import {speedFromPercent,percentFromSpeed} from './flickTuning';
import {originZone,landingOrigin,rangeMetrics,neutralRadius,vectorPreview} from './touchGeometry';

type Action=TouchRegion['actions'][number];
export function TouchMotionSettings({region,action,edit,canvas,testing}:{testing:boolean;canvas:SVGSVGElement|null;region:TouchRegion;action:Action;edit:(fn:(a:Action)=>void)=>void}) {
  const geometry=action.geometry??'floating_radius',shape='circle' as const;
  const zoneSize=action.originZone??40,zoneShape=action.originShape??'region';
  const threshold=action.speedPercent??percentFromSpeed(action.minimumSpeed);
  const flickMode=action.flickMode??(action.minimumSpeed>0?'speed':'stick');
  const speed=action.mode==='flick'&&flickMode==='speed';
  const [sample,setSample]=useState<[number,number]>([.5,.5]);
  const [start,setStart]=useState<[number,number]>([.5,.5]);
  const [dragging,setDragging]=useState(false);
  useEffect(()=>{setSample([.5,.5]);setStart([.5,.5]);setDragging(false)},[testing,geometry,region.id]);
  const r=region.rect,absolute=(p:[number,number]):[number,number]=>[r[0]+p[0]*r[2],r[1]+p[1]*r[3]];
  const edge=geometry!=='floating_radius'&&!speed;
  const origin=speed?absolute(start):landingOrigin(r,absolute(start),zoneSize,zoneShape),point=absolute(sample),dead=action.centerSize??0;
  const [zoneX,zoneY]=originZone(r,zoneSize,zoneShape);
  const [sx,sy]=rangeMetrics(r,shape),neutral=neutralRadius(r,origin,action.radius,edge,dead,shape);
  const cx=(origin[0]-r[0])*600,cy=(origin[1]-r[1])*300;
  const v=vectorPreview(r,origin,point,action.radius,edge,dead,shape);
  const maxRadius=Math.hypot(r[2]*sx,r[3]*sy)/2;
  const range=(label:string,value:number,min:number,max:number,change:(v:number)=>void)=><label className="touch-range">{label}<output>{value.toFixed(1)}%</output><input type="range" aria-label={label} min={min} max={max} step={.1} value={value} onChange={e=>change(Number(e.target.value))}/></label>;
  const local=(e:React.PointerEvent<SVGSVGElement>):[number,number]=>{const b=e.currentTarget.getBoundingClientRect();return [Math.max(0,Math.min(1,(e.clientX-b.left)/b.width)),Math.max(0,Math.min(1,(e.clientY-b.top)/b.height))]};
  return <div className="touch-motion-settings">
    {action.mode==='flick'&&<label>FlickStick 方式<select aria-label="FlickStick 方式" value={flickMode} onChange={e=>edit(a=>{a.flickMode=e.target.value as Action['flickMode']})}><option value="speed">快速滑动 · 单次转向</option><option value="stick">摇杆式 · 转向与边缘扫动</option></select></label>}
    {!speed&&<label>中心与范围<select aria-label="中心与范围" value={geometry==='floating_edge'?'fixed_edge':geometry} onChange={e=>edit(a=>{a.geometry=e.target.value as Action['geometry']})}>
      <option value="fixed_edge">中心区落点 → 区域边缘</option>
      <option value="floating_radius">中心区落点 → 指定半径</option>
    </select></label>}
    {!speed&&<><label>落点区域形状<select aria-label="落点区域形状" value={zoneShape} onChange={e=>edit(a=>{a.originShape=e.target.value as Action['originShape']})}><option value="region">跟随区域长宽比</option><option value="circle">圆形</option><option value="any">任意区域 · 整个区域均可落点</option></select></label>
    {zoneShape!=='any'&&range('落点区域大小',zoneSize,0,100,n=>edit(a=>{a.originZone=n}))}
    <p className="hint">蓝色落点区域内的首次接触位置成为本次虚拟中心，抬指后重新确定；选择任意区域时，整块区域内均可落点。其余模式在蓝色区域外落点时使用几何中心，大小为 0% 时固定在几何中心。</p></>}
    {!edge&&!speed&&range('满幅半径（触摸板高度比例）',action.radius*100,.5,Math.min(100,Math.max(maxRadius*100,action.radius*100)),n=>edit(a=>{a.radius=n/100}))}
    {!edge&&!speed&&<p className="hint">区域中心到最远角约 {(maxRadius*100).toFixed(1)}%。拖动滑条可直接查看左侧虚线范围；超出区域的部分按“区域外行为”处理。</p>}
    {range(speed?'起步保护范围（触摸板高度比例）':'落点静止区大小',dead*100*(speed?action.radius:1),0,80*(speed?action.radius:1),n=>edit(a=>{a.centerSize=n/100/(speed?action.radius:1)}))}
    {!speed&&<p className="hint">落点静止区是围绕本次落点的圆形无输出范围；图中圆形用于展示幅度大小，并非固定位置。开启试拖可查看它随落点确定的位置。</p>}
    {speed&&<>{range('快速滑动速度门槛',threshold,0,100,n=>edit(a=>{a.speedPercent=n;a.minimumSpeed=speedFromPercent(n)}))}
    <p className="hint">0 不限速度；100 约为 0.1 秒划过整板宽度或高度。{threshold>0?`当前约 ${Math.round(1000/speedFromPercent(threshold))} 毫秒划过整板。`:'仍需离开起步保护区。'}</p></>}
    <p className="hint">{speed?'保护范围内不会转向；越过范围且达到最低速度后，每次接触只转向一次。':edge?'中心静止区内不输出，离开后逐渐增强，到区域边缘达到满幅。':'中心静止区内不输出，到虚线范围达到满幅。'}每次抬指后重新接触，都会重设原点。</p>
    {action.mode==='flick'&&<FlickSettings value={{snap:80,sweep:70,releaseSpeed:2.5,inner:50,outer:90,...action.flickTuning,snapOnly:false}} speedOnly={speed} onChange={v=>edit(a=>{a.flickTuning=v})}/>}
    {canvas&&createPortal(<g pointerEvents={testing?'auto':'none'} onPointerDown={e=>e.stopPropagation()} onPointerMove={e=>e.stopPropagation()} onPointerUp={e=>e.stopPropagation()}>
      <svg x={r[0]*600} y={r[1]*300} width={r[2]*600} height={r[3]*300} viewBox={`0 0 ${r[2]*600} ${r[3]*300}`} preserveAspectRatio="none" className="touch-range-overlay" aria-label="触摸运动范围预览" onPointerDown={e=>{if(!testing)return;const p=local(e);setStart(p);setSample(p);setDragging(true);e.currentTarget.setPointerCapture(e.pointerId)}} onPointerMove={e=>{if(dragging)setSample(local(e))}} onPointerUp={()=>setDragging(false)} onPointerCancel={()=>setDragging(false)}>
        {testing&&<rect width={r[2]*600} height={r[3]*300} fill="transparent" className="touch-preview-hit"/>}
        {!speed&&zoneShape==='any'&&<rect width={r[2]*600} height={r[3]*300} className="touch-preview-origin-zone"/>}
        {!speed&&zoneShape!=='any'&&<ellipse cx={r[2]*300} cy={r[3]*150} rx={zoneX*600} ry={zoneY*300} className="touch-preview-origin-zone"/>}
        {!speed&&(edge?<rect x="2" y="2" width={Math.max(0,r[2]*600-4)} height={Math.max(0,r[3]*300-4)} rx="8" className="touch-preview-radius"/>:<ellipse cx={cx} cy={cy} rx={action.radius/sx*600} ry={action.radius/sy*300} className="touch-preview-radius"/>)}
        <ellipse cx={cx} cy={cy} rx={neutral/sx*600} ry={neutral/sy*300} className="touch-preview-center"/>
        {dragging&&<circle cx={sample[0]*r[2]*600} cy={sample[1]*r[3]*300} r="6" className="touch-preview-finger"/>}
      </svg>
      {testing&&<text x={r[0]*600+8} y={(r[1]+r[3])*300-10} fill="var(--foreground)" fontSize="11" pointerEvents="none">{dragging?(speed?'手指位置':`输出 X ${v[0].toFixed(2)} · Y ${v[1].toFixed(2)}`):'按住区域试拖 · 不发送实际输入'}</text>}
    </g>,canvas)}
  </div>;
}
