import type {InputControl} from './inputPresentation';

export type AxisDirection='x'|'y'|'left'|'right'|'up'|'down';

export type AxisPart={id:string;direction:AxisDirection};

export const directionLabels:Record<AxisDirection,string>={x:'横向双向',y:'纵向双向',left:'向左',right:'向右',up:'向上',down:'向下'};

export const composedId=(parts:AxisPart[],kind:'stick'|'bipolar'='stick')=>(kind==='bipolar'?'Bipolar:':'Axes:')+encodeURIComponent(JSON.stringify(parts));
export const isBipolarComposition=(id:string)=>id.startsWith('Bipolar:');

export function composedParts(id:string):AxisPart[]|null {

 try {if(!id.startsWith('Axes:')&&!isBipolarComposition(id))return null;const parts=JSON.parse(decodeURIComponent(id.slice(id.indexOf(':')+1)));

 if(!Array.isArray(parts)||parts.length<2||parts.length>64||parts.some(p=>!p||typeof p.id!=='string'||!p.id||!Object.hasOwn(directionLabels,p.direction))||new Set(parts.map(p=>p.id)).size!==parts.length)return null;

 if(isBipolarComposition(id)&&parts.some(p=>!['left','right','x'].includes(p.direction)))return null;
 return parts;}catch{return null;}

}

export const isUnipolar=(c:InputControl)=>c.unipolar===true||c.kind==='trigger'||!!c.semantic?.endsWith('_trigger');

export function validateParts(parts:AxisPart[],raw:InputControl[]) {

 const slots=new Set<string>();

 for(const p of parts){const c=raw.find(c=>c.id===p.id&&c.kind==='axis');if(!c)throw Error('组合来源轴不可用');

 if(isUnipolar(c)&&['x','y'].includes(p.direction))throw Error('单向轴请选择左、右、上或下');

 const directions=p.direction==='x'?['left','right']:p.direction==='y'?['up','down']:[p.direction];

 for(const direction of directions){if(slots.has(direction))throw Error('同一方向请只绑定一个来源轴');slots.add(direction);}}


}

export type ResolvedAxisPart=AxisPart&{channel:number;unipolar:boolean};

// Same normalized directional sum as portable Core. Telemetry is presentation only.

export function composedValue(parts:ResolvedAxisPart[],axes:number[]):[number,number] {

 const out:[number,number]=[0,0];for(const p of parts){const raw=axes[p.channel]??(p.unipolar?-32768:0);

 let v=p.unipolar?(raw+32768)/65535:raw/(raw<0?32768:32767);

 if(!['x','y'].includes(p.direction))v=Math.max(0,v);

 out[['y','up','down'].includes(p.direction)?1:0]+=v*(['left','up'].includes(p.direction)?-1:1);}

 return out.map(v=>Math.max(-1,Math.min(1,v))) as [number,number];

}

