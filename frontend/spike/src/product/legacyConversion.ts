import type {Draft} from './model';
// Older output conversion wrote only the threshold marker. Recover its explicit
// user choice into the parameters actually consumed by the compiler/editor.
export function repairLegacyConversions(d:Draft){
 for(const rows of Object.values(d.buttons))for(const b of rows){
  if(b.conversion?.kind!=='threshold')continue;
  const start=b.conversion.threshold;
  if(!Number.isFinite(start)||start<0||start>=100)continue;
  b.triggerOutput={start,end:Math.max(b.triggerOutput?.end??95,start+1),hysteresis:Math.min(b.triggerOutput?.hysteresis??3,start)};
 }
 return d;
}
