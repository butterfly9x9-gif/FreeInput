import {behaviorNames,type Behavior} from './model';
import {inputKind,mappingPadTargets,mouseTargets} from './capabilities';
export function relationLabel(device:string,input:string,b:Behavior,output:string){
 if(b.region)return (b.region.width<360?'方向区域':b.region.inner===0&&b.region.outer===100?'整个摇杆':'外环')+` · ${b.region.inner}–${b.region.outer}%`;
 if(b.axisMapping?.range)return `范围 ${b.axisMapping.range.start}–${b.axisMapping.range.end}%`;
 if(b.ringSector!==undefined)return '外环区域 '+(b.ringSector+1);
 if(b.directionSector!==undefined)return `到按键 · 方向区域 ${b.directionSector+1}`;
 if(['stick','trigger','axis'].includes(inputKind(input,device))){
  const kind=[...mappingPadTargets(output),...mouseTargets].find(t=>t.id===b.target)?.kind;
  return ['stick','axis','trigger'].includes(kind??'')?'到轴':['mouse:angle','mouse:center'].includes(b.target)?'视角动作':b.target==='mouse:flick'?'到 FlickStick':b.target==='mouse:snap'?'到单 Flick':kind==='motion'?'到鼠标':'到按键';
 }
 return behaviorNames[b.type]+(['hold','double'].includes(b.type)?` · ${b.ms}ms`:'');
}
