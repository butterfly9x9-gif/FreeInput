import type {DirectionMap} from './model';
export const bearingDelta=(a:number,b:number)=>((a-b)%360+540)%360-180;
export function sectorMembers(v:DirectionMap,angle:number){return v.sectors.flatMap((s,i)=>{const d=bearingDelta(angle,s.center);return d>=-s.width/2&&d<s.width/2?[i]:[]})}
// Disjoint angular slices, so overlap is rendered once instead of opaque layers.
export function directionSlices(v:DirectionMap){
 const ends=[0,360,...v.sectors.flatMap(s=>[s.center-s.width/2,s.center+s.width/2].map(a=>(a%360+360)%360))].sort((a,b)=>a-b);
 return ends.slice(1).flatMap((end,i)=>end-ends[i]>.0001?[{start:ends[i],end,members:sectorMembers(v,(ends[i]+end)/2)}]:[]);
}
export function resizeDirection(v:DirectionMap,index:number,edge:-1|1,angle:number):DirectionMap{
 const n=structuredClone(v),s=n.sectors[index];
 if(n.mode==='overlap'){s.width=Math.max(2,Math.min(178,2*edge*bearingDelta(angle,s.center)));return n;}
 // The clockwise seam belongs to both adjacent sectors; never introduce gaps.
 const end=s.center+s.width/2,start=s.center-s.width/2,next=n.sectors[(index+1)%n.sectors.length],nextEnd=end+next.width;
 const boundary=Math.max(start+2,Math.min(nextEnd-2,end+bearingDelta(angle,end)));
 s.center=(start+boundary)/2;s.width=boundary-start;next.center=(boundary+nextEnd)/2;next.width=nextEnd-boundary;
 return n;
}
