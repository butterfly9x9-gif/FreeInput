import {FieldGroup} from '@/components/ui/field';
import {Choice,NumberField} from './controls';
import {EndpointChoice} from './EndpointChoice';
import {behaviorNames,type Behavior} from './model';
import type {Entity} from './EntityList';
import './button-behavior.css';

type Mode=NonNullable<Behavior['chordMode']>;
type Match=NonNullable<Behavior['chordMatch']>;
type Props={
 type:Behavior['type'];onType:(type:Behavior['type'])=>void;
 exclusive:boolean;onExclusive:(exclusive:boolean)=>void;
 ms:number;onMs:(ms:number)=>void;
 chord:string;onChord:(id:string)=>void;members:Entity[];
 chordMode:Mode;onChordMode:(mode:Mode)=>void;chordMatch:Match;onChordMatch:(match:Match)=>void;
};
const modes:Record<Mode,string>={held:'同时按住',unordered:'限时组合 · 不限顺序',ordered:'限时组合 · 主键优先'};
export function ButtonBehaviorSettings({type,onType,exclusive,onExclusive,ms,onMs,chord,onChord,members,chordMode,onChordMode,chordMatch,onChordMatch}:Props){
 const advanced=['hold','double','chord'].includes(type);
 const chosen=chord.split(/\s*\+\s*/).filter(Boolean);
 const update=(ids:string[])=>onChord([...new Set(ids)].join(' + '));
 const timing=<NumberField label={type==='hold'?'长按阈值':type==='double'?'双击间隔（释放到再次按下）':'组合窗口'} value={ms} min={1} max={2000} unit="ms" onChange={onMs}/>;
 return <div className="button-behavior-settings" data-advanced={advanced}>
  <FieldGroup className="behavior-trigger-fields">
   <Choice label="触发行为" value={behaviorNames[type]} options={Object.values(behaviorNames)} onChange={v=>onType(Object.entries(behaviorNames).find(([,label])=>label===v)![0] as Behavior['type'])}/>
   {!advanced&&<Choice label="行为关系" value={exclusive?'互斥手势':'独立触发'} options={['互斥手势','独立触发']} onChange={v=>onExclusive(v==='互斥手势')} help={exclusive?'普通短按为释放后确认；有双击时再等待判定窗口。':'普通按下即时生效，高级行为可以叠加。'}/>}
   {type==='chord'?<Choice label="组合形式" value={modes[chordMode]} options={Object.values(modes)} onChange={v=>onChordMode((Object.keys(modes) as Mode[]).find(k=>modes[k]===v)!)}/>:advanced?timing:null}
  </FieldGroup>
  {type==='chord'&&<>
   <div className="chord-members" aria-label="组合成员">{chosen.map((id,i)=><article className="chord-member" key={id}><EndpointChoice appearance="card" items={members.filter(c=>c.id===id||!chosen.includes(c.id))} value={id} label="替换组合成员" onSelect={v=>update(chosen.map((n,j)=>i===j?v:n))}/><button className="remove-relation" aria-label={'删除组合成员 '+(members.find(c=>c.id===id)?.label??id)} onClick={()=>update(chosen.filter(n=>n!==id))}>×</button></article>)}
   {members.some(c=>!chosen.includes(c.id))&&<EndpointChoice appearance="card" items={members.filter(c=>!chosen.includes(c.id))} value="" label="＋ 新组合键" onSelect={v=>update([...chosen,v])}/>}
   </div>
   {!chosen.length&&<p className="hint">添加组合成员后生效。</p>}
   <FieldGroup className="behavior-timing-fields"><Choice label="触发条件" value={chordMatch==='any'?'任一':'全部'} options={['任一','全部']} onChange={v=>onChordMatch(v==='任一'?'any':'all')} help="主键始终需要按住；此条件用于组合成员。"/>{chordMode!=='held'&&timing}</FieldGroup>
  </>}
 </div>;
}
