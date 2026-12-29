import type {ArtControl} from './ControllerArt';
export function controlSize(c:ArtControl):[number,number]{
 return c.shape==='stick'?[124,124]:c.shape==='touch'?[140,90]:['trigger','shoulder','back'].includes(c.shape??'')?[128,60]:c.shape==='small'?[86,60]:[64,84];
}
// Raw layouts use the same measured cells for every device and every control.
export function packControls(controls:ArtControl[],width=600,gap=20){
 let x=gap,y=gap,row=0;const result=new Map<string,[number,number]>();
 for(const c of controls){const [w,h]=controlSize(c);if(x+w+gap>width){x=gap;y+=row+gap;row=0;}result.set(c.id,[x+w/2,y+h/2]);x+=w+gap;row=Math.max(row,h);}
 return result;
}
export function avoidControlOverlap(items:{id:string;x:number;y:number;w:number;h:number}[],gap=12){
 const placed:typeof items=[];
 for(const item of items){const next={...item};for(;;){const conflicts=placed.filter(p=>Math.abs(next.x-p.x)<(next.w+p.w)/2+gap&&Math.abs(next.y-p.y)<(next.h+p.h)/2+gap);if(!conflicts.length)break;next.y=Math.max(...conflicts.map(p=>p.y+p.h/2))+gap+next.h/2;}placed.push(next);}
 return placed;
}
