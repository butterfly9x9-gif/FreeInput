import {ArrowUpRight,RotateCw} from 'lucide-react';
// Shared by the output canvas and collapsed selection menu.
export function CameraIcon({target}:{target:string}){
 if(target==='mouse:center')return <span className="camera-icon" aria-hidden="true">⊙</span>;
 return <span className="camera-icon" aria-hidden="true">{target==='mouse:flick'?<><RotateCw/><ArrowUpRight/></>:target==='mouse:snap'?<ArrowUpRight/>:<RotateCw/>}</span>;
}
