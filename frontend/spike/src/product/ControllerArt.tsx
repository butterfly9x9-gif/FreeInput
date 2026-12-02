import {TouchContacts} from './TouchContacts';
import {useInputSnapshot} from './InputMonitor';
import {controlVisual,stickClickTarget} from './controlVisuals';
import {useVisualMode} from "./VisualMode";
import {ControlLayout} from "./ControlLayout";
import {AssetCanvas} from "./AssetCanvas";
import {gamepadAssets,assetSpots,controlSlot,type GamepadAsset} from "./deviceAssets";
export type ArtControl = {
  id: string; customLabel?:boolean;
  inputKind?:string;
  presentation?:boolean;
  label: string;
  name: string;
  x: number;
  y: number;
  shape?:
    | "stick"
    | "trigger"
    | "shoulder"
    | "touch"
    | "dpad"
    | "small"
    | "back";
};

export function ControllerArt({asset,controls,selected="",mapped=[],onSelect,label,className="",layoutKey,ungrouped=false}:{layoutKey?:string;ungrouped?:boolean;asset:GamepadAsset;controls:ArtControl[];selected?:string;mapped?:string[];onSelect:(id:string)=>void;label:string;className?:string}) {
 const {mode}=useVisualMode();const live=useInputSnapshot();
 controls=ungrouped?controls:controls.map(c=>c.presentation?c:controlVisual(c,asset));
 if(mode==="controls"||ungrouped) return <ControlLayout {...{asset,controls,selected,mapped,onSelect,label,className,layoutKey,ungrouped}}/>;
 const artwork=gamepadAssets[asset], spots=assetSpots(asset), [ox,oy,w,h]=artwork.box;
 spots.L3=spots['left-stick'];spots.R3=spots['right-stick'];
 const integrated=(c:ArtControl)=>controls.some(a=>a.shape==='stick'&&stickClickTarget(a.id)===c.id);
 const front=controls.filter(c=>spots[controlSlot(c.id)] && c.shape!=="back"&&!integrated(c));
 const auxiliary=controls.filter(c=>!front.includes(c)&&!integrated(c));
 return <div className="device-art-frame">
  <AssetCanvas asset={asset} url={artwork.url} box={artwork.box} label={label} className={className}>
   {front.map(c=>{const [px,py,rx,ry]=spots[controlSlot(c.id)], x=ox+px*w/100,y=oy+py*h/100;
    const press=c.shape==='stick'?controls.find(a=>a.id===stickClickTarget(c.id)):undefined;
    return <g key={c.id} data-control={c.id} role="button" tabIndex={0} aria-label={c.name} aria-pressed={selected===c.id}
     className={"art-control asset-control "+(live?.buttons.includes(c.id)||(c.inputKind==='trigger'&&(live?.triggers[['R2','pad:rt'].includes(c.id)?1:0]??0)>.01)?"physically-down ":"")+(selected===c.id?"selected ":"")+(mapped.includes(c.id)?"mapped":"")}
     onClick={()=>onSelect(c.id)} onKeyDown={e=>{if(e.key==="Enter"||e.key===" "){e.preventDefault();onSelect(c.id)}}}>
     <title data-translate={c.customLabel?"no":undefined}>{c.name+(mapped.includes(c.id)?" · 已映射":"")}</title>
     {ry ? <rect className="control-surface" x={x-rx*w/100} y={y-ry*h/100} width={rx*w/50} height={ry*h/50} rx={w*.009}/> : <circle className="control-surface" cx={x} cy={y} r={rx*w/100}/>}
     {press&&<circle className="control-surface" data-control={press.id} cx={x+(live?.sticks[c.id]?.[0]??0)*rx*w/200} cy={y-(live?.sticks[c.id]?.[1]??0)*rx*w/200} r={rx*w/180} role="button" tabIndex={0} aria-label={press.name} aria-pressed={selected===press.id} style={{fill:selected===press.id?'var(--primary)':undefined}} onClick={e=>{e.stopPropagation();onSelect(press.id)}} onKeyDown={e=>{if(e.key==='Enter'||e.key===' '){e.stopPropagation();e.preventDefault();onSelect(press.id)}}}/>}
     {c.shape==='touch'&&ry!==undefined&&<TouchContacts touches={live?.touches} pad={c.id} x={x-rx*w/100} y={y-ry*h/100} width={rx*w/50} height={ry*h/50} radius={w*.005}/>}
     {mapped.includes(c.id)&&<circle className="asset-mapped-dot" cx={x+rx*w/100*.7} cy={y-(ry?ry*h:rx*w)/100*.7} r={w*.004}/>}
    </g>;
   })}
  </AssetCanvas>
  {auxiliary.length>0&&<div className="back-controls asset-auxiliary" aria-label="图外辅助控件"><span>未在正面展示</span>{auxiliary.map(c=><button key={c.id} role="button" aria-label={c.name} aria-pressed={selected===c.id} className={"art-control visual-key "+(selected===c.id?"selected ":"")+(mapped.includes(c.id)?"mapped-key":"")} onClick={()=>onSelect(c.id)}><span translate={c.customLabel?"no":undefined}>{c.label}</span><small>{c.shape==="back"?"背部拨片":c.shape==="trigger"?"扳机":"按键"}</small></button>)}</div>}
 </div>;
}


