import type {Point} from './model';
// Same bounded rational segment as Core response_segment::evaluate.
export function segment(t:number,bend=0){t=Math.max(0,Math.min(1,t));const k=2**(bend/25);return t/(k+(1-k)*t)}
export function tangent(p:Point[],i:number){
 const secant=(a:number)=>(p[a+1].y-p[a].y)/(p[a+1].x-p[a].x);
 if(i===0)return secant(0);if(i===p.length-1)return secant(i-1);
 const l=secant(i-1),r=secant(i);return l>0&&r>0?2*l*r/(l+r):0;
}
export function between(p:Point[],i:number,t:number,flatStart=false,flatEnd=false){
 const a=p[i],b=p[i+1];t=Math.max(0,Math.min(1,t));
 if(!a.smooth&&!b.smooth&&!flatStart&&!flatEnd)return a.y+(b.y-a.y)*segment(t,a.bend);
 const dx=b.x-a.x,dy=b.y-a.y,m0=flatStart?0:a.smooth?tangent(p,i)*dx:dy,m1=flatEnd?0:b.smooth?tangent(p,i+1)*dx:dy,t2=t*t,t3=t2*t;
 return (2*t3-3*t2+1)*a.y+(t3-2*t2+t)*m0+(-2*t3+3*t2)*b.y+(t3-t2)*m1;
}
export function responseAt(points:Point[],x:number){
 for(let i=1;i<points.length;i++)if(x<=points[i].x){const a=points[i-1],b=points[i];return between(points,i-1,(x-a.x)/(b.x-a.x))}
 return points.at(-1)!.y;
}
export function sampledCurve(points:Point[],px:(x:number)=>number,py:(y:number)=>number){
 return points.slice(0,-1).map((a,i)=>Array.from({length:49},(_,j)=>{
  const b=points[i+1],t=j/48;return `${i===0&&j===0?'M':'L'}${px(a.x+(b.x-a.x)*t)} ${py(between(points,i,t))}`;
 }).join(' ')).join(' ');
}

// A bend belongs to the segment leaving a knot. The end knot is excluded.
export function applyIntervalBend(points:Point[],start:number,end:number,bend:number):Point[]{
 if(!Number.isInteger(start)||!Number.isInteger(end)||start<0||end>=points.length||start>=end||!Number.isFinite(bend))return points;
 const value=Math.max(-100,Math.min(100,bend));
 return points.map((point,i)=>i>=start&&i<=end?{...point,...(i<end?{bend:value}:{}),smooth:false}:point);
}
export function curvePointLabel(index:number,count:number){
 return index===0?'起点':index===count-1?'终点':`控制点 ${index}`;
}
