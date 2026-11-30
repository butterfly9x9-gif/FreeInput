import {useInputSnapshot} from './InputMonitor';
import {useVisualMode} from "./VisualMode";
import {SegmentedMouse} from "./SegmentedMouse";
import mouse from "../assets/mouse/mouse-02.svg?url";
import {AssetCanvas} from "./AssetCanvas";
export function MouseArt({value,onSelect,mapped=[]}:{value:string;onSelect:(id:string)=>void;mapped?:string[]}) {
 const {mode}=useVisualMode();const live=useInputSnapshot();
 if(mode==="controls") return <SegmentedMouse {...{value,onSelect,mapped}}/>;
 // Coordinates belong to the downloaded 24-unit artwork, not the container.
 const spots = [["mouse:left","左键",8,7.4,2.4,3.4],["mouse:right","右键",16,7.4,2.4,3.4],["mouse:middle","中键",12,8,1.45,1.95]] as const;
 return <div className="mouse-asset-group">
 <AssetCanvas asset="hugeicons-mouse-02" url={mouse} box={[0,0,24,24]} label="可点击鼠标" className="mouse-asset">
 {spots.map(([id,label,x,y,rx,ry])=><g key={id} role="button" tabIndex={0} aria-label={label} aria-pressed={value===id} data-control={id}
 className={"art-control asset-control "+(live?.buttons.includes(id)?"physically-down ":"")+(value===id?"selected ":"")+(mapped.includes(id)?"mapped":"")}
 onClick={()=>onSelect(id)} onKeyDown={e=>{if(e.key==="Enter"||e.key===" "){e.preventDefault();onSelect(id)}}}>
 <title>{label}</title><rect className="control-surface" x={x-rx} y={y-ry} width={rx*2} height={ry*2} rx={.8}/>
 {mapped.includes(id)&&<circle className="asset-mapped-dot" cx={x+rx-.5} cy={y-ry+.5} r={.18}/>}
 </g>)}
 </AssetCanvas>
 <div className="mouse-side-actions" aria-label="鼠标辅助侧键">{[["mouse:x1","侧键 1"],["mouse:x2","侧键 2"]].map(([id,label])=><button key={id} role="button" aria-label={label} aria-pressed={value===id} className={"art-control "+(live?.buttons.includes(id)?"physically-down ":"")+(value===id?"selected ":"")+(mapped.includes(id)?"mapped-key":"")} onClick={()=>onSelect(id)}>{label}</button>)}</div>
 </div>;
}
