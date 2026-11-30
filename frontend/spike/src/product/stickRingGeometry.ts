import type {StickRing} from './stickRingModel';
export const ringPoint=(a:number,r:number)=>[140+Math.sin(a*Math.PI/180)*r,140-Math.cos(a*Math.PI/180)*r];
export function ringBand(inner:number,outer:number,center:number,width:number){
 const w=Math.min(width,359.999),a=center-w/2,b=center+w/2;
 return `M${ringPoint(a,outer)} A${outer} ${outer} 0 ${w>180?1:0} 1 ${ringPoint(b,outer)} L${ringPoint(b,inner)} A${inner} ${inner} 0 ${w>180?1:0} 0 ${ringPoint(a,inner)} Z`;
}
// Presentation coordinates have positive Y up; production source axes have positive Y down.
export function ringMembers(r:StickRing,xy?:readonly [number,number]|null){
 if(!r.enabled||!xy)return [];
 const radius=Math.min(100,Math.hypot(...xy)*100),bearing=Math.atan2(xy[0],xy[1])*180/Math.PI;
 if(radius<r.inner||(r.outer<100&&radius>=r.outer))return [];
 return r.sectors.flatMap((s,i)=>{const delta=((bearing-s.center+180)%360+360)%360-180;return s.width===360||(delta>=-s.width/2&&delta<s.width/2)?[i]:[]});
}
