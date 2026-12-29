// UI coordinates are physical travel; persisted regions remain post-deadzone percentages.
export type Deadzone={inner:number;outer:number};
export type Region={inner:number;outer:number;center:number;width:number};
export function physical(v:number,d:Deadzone){return Math.sign(v)*(d.inner+(d.outer-d.inner)*Math.abs(v)/100)}
export function effective(v:number,d:Deadzone){return Math.sign(v)*Math.max(0,Math.min(100,(Math.abs(v)-d.inner)/Math.max(.001,d.outer-d.inner)*100))}
export function scalarBands(start:number,end:number,d:Deadzone){
 const lo=Math.min(start,end),hi=Math.max(start,end),bands:number[][]=[];
 if(lo<0)bands.push([physical(lo,d),hi<0?physical(hi,d):-d.inner]);
 if(hi>0)bands.push([lo>0?physical(lo,d):d.inner,physical(hi,d)]);
 return bands;
}

// Reachable signs come from layout composition, never device/protocol names.
export function reachableLimits(c?:{id?:string;unipolarX?:boolean;unipolarY?:boolean;axisSources?:{direction:string;unipolar:boolean}[]}){
 if(!c?.axisSources?.length)return [c?.unipolarX?0:-1,1,-1,c?.unipolarY?0:1];
 let left=false,right=false,up=false,down=false;
 for(const p of c.axisSources){if(p.direction==='x'){right=true;left||=!p.unipolar}if(p.direction==='y'){down=true;up||=!p.unipolar}left||=p.direction==='left';right||=p.direction==='right';up||=p.direction==='up';down||=p.direction==='down'}
 return [left?-1:0,right?1:0,down?-1:0,up?1:0];
}
