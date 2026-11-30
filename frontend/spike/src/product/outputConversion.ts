import {conversionRows,targetInfo} from './capabilities';
import {repairLegacyConversions} from './legacyConversion';
import type {Draft} from './model';

export const removeMapping='__remove_mapping__';
// Conversion always edits a copy. Empty choices are unresolved; removal is explicit.
export function convertOutput(source:Draft,next:string,principle:string,choices:Record<string,string>,threshold:number):Draft{
 const d=repairLegacyConversions(structuredClone(source));
 for(const row of conversionRows(source,next,principle)){
  const target=choices[row.id]||row.to;
  if(!target)throw Error('请为不兼容的映射选择替代输出或“不映射”');
  const remove=target===removeMapping;
  if(row.id==='touch-passthrough'){if(remove)d.touchPassthrough=false;continue}
  if(row.id.startsWith('touch-action:')){
   for(const region of d.touchRegions??[]){
    if(remove)region.actions=region.actions.filter(a=>a.id!==row.id.slice(13));
    else{const a=region.actions.find(a=>a.id===row.id.slice(13));if(a)a.target=target}
   }
   continue;
  }
  if(row.id.startsWith('touch:')){if(remove)delete d.routes.touch[row.id.slice(6)];else d.routes.touch[row.id.slice(6)]=target;continue}
  if(row.id.startsWith('route:')){
   const m=row.id.slice(6) as 'simple'|'quaternion';
   d.routes[m]=remove?'':target;
   if(remove)d.gyroEnabled=false;
   else if(target!=='imu:virtual')d.aim[m].imuMode='匹配游戏空间';
   continue;
  }
  for(const [input,bindings] of Object.entries(d.buttons)){
   const b=bindings.find(b=>b.id===row.id);if(!b)continue;
   if(remove){d.buttons[input]=bindings.filter(b=>b.id!==row.id);continue}
   b.target=target;
   if(row.level==='有损转换'&&targetInfo(target,next)?.kind==='digital'){
    if(!Number.isFinite(threshold)||threshold<1||threshold>99)throw Error('扳机阈值须为 1–99%');
    b.conversion={kind:'threshold',threshold};
    b.triggerOutput={start:threshold,end:Math.max(b.triggerOutput?.end??95,threshold+1),hysteresis:Math.min(b.triggerOutput?.hysteresis??3,threshold)};
   }else if(b.conversion?.kind==='threshold'&&targetInfo(target,next)?.kind==='trigger')delete b.conversion;
  }
 }
 d.output=next;
 return d;
}
