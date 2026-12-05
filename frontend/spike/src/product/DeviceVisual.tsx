import {controlVisual} from './controlVisuals';
import {activeLayout} from './controlLayouts';
import {useControlLayouts} from './useControlLayouts';
import {InputSnapshotScope} from "./InputMonitor";
import {inputAsset} from "./deviceAssets";
import { names, devices, inputControls } from "./model";
import { ControllerArt, type ArtControl } from "./ControllerArt";
export function DeviceVisual({
  device = "dse",
  selected = "",
  onSelect = () => {},
  compact = false,
  showMotion = false,
  allowed,
  mapped = [],
}: {
  device?: string;
  selected?: string;
  onSelect?: (id: string) => void;
  compact?: boolean;
  showMotion?: boolean;
  allowed?: string[];
  mapped?: string[];
}) {
  useControlLayouts();
  const def = devices.find((d) => d.id === device)!;
  const visual = inputAsset(def);
  const custom=activeLayout(def),paired=new Set(custom?.groups.filter(g=>g.type==='stick').flatMap(g=>g.members)??[]);
  const controls:ArtControl[]=inputControls(def).filter(c=>!paired.has(c.id)).map((c,i)=>({id:c.id,customLabel:c.customLabel,inputKind:c.kind,name:def.controls?c.label:names[c.id]??c.label,label:c.label,x:75+(i%4)*150,y:80+Math.floor(i/4)*140,shape:c.kind==='stick'?'stick':['shoulder','trigger','back'].includes(c.role??'')?c.role as 'shoulder'|'trigger'|'back':'small'}));
  if(custom&&custom.mode!=='raw'&&def.layout!=='generic')controls.forEach((c,i)=>{const v=controlVisual(c,visual.asset),meta=custom.controls[c.id];controls[i]={...v,presentation:true,label:meta?.label??v.label,name:meta?.label??v.name,...(['shoulder','trigger','back'].includes(meta?.role??'')?{shape:meta!.role as 'shoulder'|'trigger'|'back'}:{})};});
  if(custom)for(const c of controls){const group=custom.groups.find(g=>g.type!=='stick'&&g.members.includes(c.id));if(group&&!custom.controls[c.id]?.label)c.label=group.type==='dpad'?['↑','→','↓','←'][group.members.indexOf(c.id)]:c.label.replace(/^按键 /,'');}
  if (def.layout === "generic" && !def.controls) {
    controls.splice(0,controls.length,
      ...Array.from({length:12},(_,i)=>({id:`HidButton${i+1}`,name:`按键 ${i+1}`,label:String(i+1),x:75+(i%6)*90,y:180+Math.floor(i/6)*85})),
      ...Array.from({length:3},(_,i)=>({id:`HidAxis${i+1}`,name:`轴控件 ${i+1}`,label:`轴 ${i+1}`,x:120+i*180,y:365,shape:"stick" as const})),
      ...Array.from({length:def.touch?2:0},(_,i)=>({id:`HidTouch${i+1}`,name:`触摸板 ${i+1}`,label:`触摸板 ${i+1}`,x:180+i*240,y:65,shape:"touch" as const})));
  }
  if (def.touch && !controls.some(c=>c.id==='Touch'||c.id.startsWith('HidTouch')))
    controls.push({id:'Touch',name:'触摸板',label:'触摸板',x:300,y:77,shape:'touch'});
  if (showMotion && def.gyro) controls.push({id:"Gyro",name:"陀螺仪 · 空间瞄准",label:"陀螺仪",x:300,y:425,shape:"small"});
  return (
    <div className="device-visual">
    {visual.representative && custom?.mode!=='raw' && def.layout!=="generic" && <p className="hint visual-fallback">相似布局示意 · {def.name}（不代表型号识别）</p>}
    <InputSnapshotScope device={device}><ControllerArt key={device}
      layoutKey={"input:"+device}
      ungrouped={custom?.mode==='raw'||def.layout==="generic"||!!custom?.groups.length}
      asset={visual.asset}
      controls={controls.filter((c) => !allowed || allowed.includes(c.id))}
      selected={selected}
      mapped={mapped}
      onSelect={onSelect}
      label={def.name + " 可交互示意图"}
      className={"controller " + (compact ? "compact" : "")}
    /></InputSnapshotScope>
    </div>
  );
}

