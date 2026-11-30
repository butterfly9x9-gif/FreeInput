import type {TouchRegion} from './model';
export type Rect = TouchRegion['rect'];
export const overlaps=(a:Rect,b:Rect)=>Math.min(a[0]+a[2],b[0]+b[2])-Math.max(a[0],b[0])>1e-9 && Math.min(a[1]+a[3],b[1]+b[3])-Math.max(a[1],b[1])>1e-9;
export const centerRadius=(r:Rect)=>Math.hypot(r[2],r[3])/2;
export function freeRect(regions:TouchRegion[]):Rect|undefined {
  for(const size of [.25,.15,.08,.03])for(let y=.05;y+size<=1;y+=.05)for(let x=.05;x+size<=1;x+=.05){
    const r:Rect=[x,y,size,size];if(!regions.some(v=>overlaps(r,v.rect)))return r;
  }
}
// Coordinates use the same authored 2:1 surface metric as the portable touch module.
export function rangeMetrics(r:Rect,shape:'circle'|'region'):[number,number] {
 const unit=Math.min(r[2]*2,r[3]);return shape==='circle'?[2,1]:[unit/r[2],unit/r[3]];
}
export function neutralRadius(r:Rect,origin:[number,number],radius:number,edge:boolean,dead:number,shape:'circle'|'region') {
 const [sx,sy]=rangeMetrics(r,shape);
 return dead*(edge?Math.max(0,Math.min((origin[0]-r[0])*sx,(r[0]+r[2]-origin[0])*sx,(origin[1]-r[1])*sy,(r[1]+r[3]-origin[1])*sy)):radius);
}
export function vectorPreview(r:Rect,origin:[number,number],point:[number,number],radius:number,edge:boolean,dead:number,shape:'circle'|'region'='circle'):[number,number] {
  const [sx,sy]=rangeMetrics(r,shape),dx=(point[0]-origin[0])*sx,dy=(point[1]-origin[1])*sy,length=Math.hypot(dx,dy);
  if(length<1e-12)return [0,0];
  const ux=dx/length,uy=dy/length;
  const reach=edge?Math.max(1e-9,Math.min(Math.abs(ux)<1e-12?Infinity:((ux>0?r[0]+r[2]:r[0])-origin[0])*sx/ux,Math.abs(uy)<1e-12?Infinity:((uy>0?r[1]+r[3]:r[1])-origin[1])*sy/uy)):radius;
  const neutral=neutralRadius(r,origin,radius,edge,dead,shape);
  const magnitude=Math.max(0,Math.min(1,(length-neutral)/Math.max(1e-9,reach-neutral)));
  return [ux*magnitude,uy*magnitude];
}

export function originZone(r:Rect,size:number,shape:'circle'|'region'|'any'):[number,number]{
 const rx=shape==='circle'?Math.min(r[2],r[3]/2)/2:r[2]/2;
 const ry=shape==='circle'?rx*2:r[3]/2;return [rx*size/100,ry*size/100];
}
export function landingOrigin(r:Rect,point:[number,number],size:number,shape:'circle'|'region'|'any'):[number,number]{
 if(shape==='any')return point;
 const center:[number,number]=[r[0]+r[2]/2,r[1]+r[3]/2], [rx,ry]=originZone(r,size,shape);
 return rx>0&&ry>0&&Math.hypot((point[0]-center[0])/rx,(point[1]-center[1])/ry)<=1?point:center;
}
