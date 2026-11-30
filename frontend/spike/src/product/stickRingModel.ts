import {pairMembers} from './controlLayouts';
import {validFlickTuning,type FlickTuning} from './flickTuning';
export type StickRing={enabled:boolean;inner:number;outer:number;sectors:{id:number;center:number;width:number;target:string}[];flickTuning?:FlickTuning};
export const ringDefaults=():StickRing=>({enabled:false,inner:80,outer:100,sectors:[{id:0,center:0,width:360,target:''}]});
export function validateStickRings(rings?:Record<string,StickRing>){
 const errors:string[]=[];
 for(const [key,r] of Object.entries(rings??{}))if((!['LS','RS'].includes(key)&&!pairMembers(key))||!r||typeof r.enabled!=='boolean'||!Number.isFinite(r.inner+r.outer)||r.inner<0||r.inner>=r.outer||r.outer>100||!Array.isArray(r.sectors)||!r.sectors.length||r.sectors.length>16||new Set(r.sectors.map(s=>s.id)).size!==r.sectors.length||r.sectors.some(s=>!Number.isInteger(s.id)||!Number.isFinite(s.center+s.width)||s.width<=0||s.width>360||typeof s.target!=='string')||(r.flickTuning&&!validFlickTuning(r.flickTuning)))errors.push('摇杆外环区域无效');
 for(const r of Object.values(rings??{}))if(r?.sectors?.some((a,i)=>r.sectors.some((b,j)=>j>i&&ringOverlap(a,b))))errors.push('外环分区不可重叠');
 return errors;
}

// Angular sectors own half-open intervals. Shared edges never trigger twice.
export function ringOverlap(a:StickRing['sectors'][number],b:StickRing['sectors'][number]){
 const distance=Math.abs(((a.center-b.center)%360+540)%360-180);
 return distance<(a.width+b.width)/2-1e-7;
}
export function partitionRing(sectors:StickRing['sectors']):StickRing['sectors']{
 if(!sectors.some((a,i)=>sectors.some((b,j)=>j>i&&ringOverlap(a,b))))return sectors.map(s=>({...s}));
 const sorted=sectors.map(s=>({...s,center:(s.center%360+360)%360})).sort((a,b)=>a.center-b.center);
 if(sorted.some((s,i)=>i>0&&s.center===sorted[i-1].center))return sectors.map((s,i)=>({...s,center:i*360/sectors.length,width:360/sectors.length}));
 return sectors.map(s=>{const i=sorted.findIndex(v=>v.id===s.id),c=sorted[i].center,prev=sorted[(i+sorted.length-1)%sorted.length].center-(i===0?360:0),next=sorted[(i+1)%sorted.length].center+(i===sorted.length-1?360:0);return {...s,center:((prev+2*c+next)/4+360)%360,width:(next-prev)/2}});
}
export function splitRing(r:StickRing,index:number):StickRing{
 const a=r.sectors[index],half=a.width/2;
 return {...r,sectors:r.sectors.flatMap((s,i)=>i!==index?[s]:[{...s,center:(s.center-half/2+360)%360,width:half},{id:Math.max(...r.sectors.map(v=>v.id))+1,center:(s.center+half/2)%360,width:half,target:''}])};
}
export function constrainRingSector(r:StickRing,index:number,change:Partial<StickRing['sectors'][number]>):StickRing{
 const old=r.sectors[index],next={...old,...change};
 const valid=(s:typeof old)=>!r.sectors.some((v,i)=>i!==index&&ringOverlap(s,v));
 let result=next;
 if(!valid(next)){let lo=0,hi=1;const delta=((next.center-old.center)%360+540)%360-180;for(let i=0;i<32;i++){const t=(lo+hi)/2;const candidate={...next,center:old.center+delta*t,width:old.width+(next.width-old.width)*t};if(valid(candidate))lo=t;else hi=t}result={...next,center:(old.center+delta*lo+360)%360,width:old.width+(next.width-old.width)*lo};}
 return {...r,sectors:r.sectors.map((s,i)=>i===index?result:s)};
}
