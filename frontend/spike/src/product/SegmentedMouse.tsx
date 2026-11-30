import {useInputSnapshot} from './InputMonitor';
export function SegmentedMouse({value,onSelect,mapped}:{value:string;onSelect:(id:string)=>void;mapped:string[]}) {
 const live=useInputSnapshot();
 const parts=[
  ['left','左键','M 140 28 H 111 C 78 28 64 52 64 82 V 153 H 140 V 124 C 133 124 129 119 129 111 V 73 C 129 66 133 61 140 61 Z'],
  ['right','右键','M 140 28 H 169 C 202 28 217 52 217 82 V 153 H 140 V 124 C 147 124 151 119 151 111 V 73 C 151 66 147 61 140 61 Z'],
  ['middle','中键','M 140 61 C 133 61 129 66 129 73 V 111 C 129 119 133 124 140 124 C 147 124 151 119 151 111 V 73 C 151 66 147 61 140 61 Z'],
  ['x1','侧键 1','M 64 114 H 59 Q 51 114 51 123 V 173 H 64 Z'],
  ['x2','侧键 2','M 64 179 H 51 V 228 Q 51 238 60 238 H 64 Z'],
 ];
 return <svg className="segmented-mouse" viewBox="0 8 330 325" role="group" aria-label="可点击鼠标" data-visual-mode="controls">
 <path className="mouse-palm" d="M 64 153 H 217 V 229 C 217 278 189 313 140 313 C 91 313 64 278 64 229 Z"/>
 {parts.map(([key,label,d])=>{const id='mouse:'+key;return <g key={id} role="button" tabIndex={0} aria-label={label} aria-pressed={value===id} data-control={id} className={'art-control modular-control '+(live?.buttons.includes(id)?'physically-down ':'')+(value===id?'selected ':'')+(mapped.includes(id)?'mapped':'')} onClick={()=>onSelect(id)} onKeyDown={e=>{if(e.key==='Enter'||e.key===' '){e.preventDefault();onSelect(id)}}}><title>{label}</title><path className="control-surface" d={d}/></g>})}
 <g className="mouse-hardware-labels" aria-hidden="true"><text x="103" y="95" textAnchor="middle">左键</text><text x="180" y="95" textAnchor="middle">右键</text><path d="M151 85H240 M57 142H24 M57 205H24"/><text x="244" y="89">滚轮 / 中键</text><text x="24" y="134">侧键 1</text><text x="24" y="197">侧键 2</text><text x="140" y="255" textAnchor="middle" className="mouse-device-title">鼠标</text></g>
 </svg>;
}
