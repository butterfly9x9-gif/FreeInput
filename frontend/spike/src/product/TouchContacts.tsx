import type {InputSnapshot} from './InputMonitor';
// Normalized source coordinates; presentation never changes touch mapping geometry.
export function TouchContacts({touches,pad,x=0,y=0,width,height,radius=6}:{touches:InputSnapshot['touches'];pad?:string;x?:number;y?:number;width:number;height:number;radius?:number}){
 return <g className="live-touch-contacts" pointerEvents="none" aria-label="实时触点">{touches?.filter(t=>(!pad||t.pad===pad)&&Number.isFinite(t.x)&&Number.isFinite(t.y)).map(t=><g key={`${t.pad}:${t.contact}`} data-touch-contact={`${t.pad}:${t.contact}`} transform={`translate(${x+Math.max(0,Math.min(1,t.x))*width} ${y+Math.max(0,Math.min(1,t.y))*height})`}><circle className="live-touch-halo" r={radius*1.8}/><circle className="live-touch-dot" r={radius}/><title>触点 {t.contact+1}</title></g>)}</g>;
}
