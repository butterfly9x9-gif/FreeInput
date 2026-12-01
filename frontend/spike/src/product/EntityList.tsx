import {roleLabels} from './controlLayouts';
import { Segments } from "./controls";
export type Entity = { customLabel?:boolean; id: string; label: string; kind: string;role?:import("./controlLayouts").ControlRole };
export const categoryLabels: Record<string, string> = {
  all: "全部",
  digital: "按键",
  stick: "摇杆 / 轴",
  axis: "摇杆单轴",
  trigger: "扳机",
  motion: "连续移动",
  impulse: "滚轮事件",
  camera: "视角动作",
};
export function CategoryTabs({
  value,
  onChange,
  label,
}: {
  value: string;
  onChange: (v: string) => void;
  label: string;
}) {
  return (
    <Segments
      label={label}
      value={value}
      onChange={onChange}
      items={[
        { value: "all", label: "全部" },
        { value: "digital", label: "按键" },
        { value: "stick", label: "摇杆" },
        { value: "trigger", label: "扳机" },
      ]}
    />
  );
}
export const entitySubgroup=(i:Entity)=>{
    if(i.role)return roleLabels[i.role];
    if(i.id.startsWith('pad:')){const slot=i.id.slice(4);if(['south','east','west','north'].includes(slot))return '面键';if(['up','right','down','left'].includes(slot))return '十字键';if(['lb','rb'].includes(slot))return '肩键';if(['lt','rt'].includes(slot))return i.kind==='digital'?'扳机键':'扳机';if(['view','menu','system'].includes(slot))return '菜单键';if(['ls','rs'].includes(slot))return '摇杆按键';if(['back-left','back-right'].includes(slot))return '背键';if(i.kind==='digital')return '额外键';}
    if(['L3','R3'].includes(i.id))return '摇杆按键';
    if(['PS','Home','Guide','Menu','View'].includes(i.id))return '菜单键';
    if(['FnL','FnR','Mute','Capture','Touch','SL','SR'].includes(i.id))return '额外键';
    if(['stick','axis'].includes(i.kind))return '摇杆 / 轴控件';
    if(i.kind==='trigger')return '扳机';
    if(['Cross','Circle','Square','Triangle'].includes(i.id))return '面键';
    if(['Up','Down','Left','Right'].includes(i.id))return '十字键';
    if(['L1','R1'].includes(i.id))return '肩键';
    if(['L2','R2'].includes(i.id))return '扳机键';
    if(i.id.startsWith('Back'))return '背键';
    if(['Menu','View'].includes(i.id))return '菜单键';
    return i.kind==='digital'?'其他按键':categoryLabels[i.kind];
  };

export function EntityList({
  items,
  value,
  onSelect,
  mapped = [],
  selected = [],
  label,
  hierarchical = false,
}: {
  hierarchical?: boolean;
  items: Entity[];
  value: string;
  onSelect: (v: string) => void;
  mapped?: string[];
  selected?: string[];
  label: string;
}) {
  const displayKind=(i:Entity)=>['mouse:angle','mouse:center'].includes(i.id)?'camera':i.kind;
  const majors=hierarchical?['按键','轴','事件']:['digital','stick','axis','trigger','motion','impulse','camera'];
  const major=(i:Entity)=>i.kind==='digital'?'按键':['stick','axis','trigger','motion'].includes(i.kind)?'轴':'事件';
  return (
    <div className="entity-list" aria-label={label}>
      {majors.map(kind=>{
        const group=items.filter(i=>(hierarchical?major(i):displayKind(i))===kind);
        const subgroups=hierarchical?[...new Set(group.map(entitySubgroup))]:[''];
        return group.length>0&&<section key={kind}>
          <header><span>{hierarchical?kind:categoryLabels[kind]}</span><small>{group.length}</small></header>
          {subgroups.map(sub=><div className="entity-subgroup" key={sub}>
            {sub&&<h4>{sub}</h4>}
            <div className="entity-grid">{group.filter(i=>!sub||entitySubgroup(i)===sub).map(i=><button key={i.id} data-entity={i.id} aria-label={label+' · '+i.label} aria-pressed={value===i.id||selected.includes(i.id)} onClick={()=>onSelect(i.id)}>
              <span translate={i.customLabel?"no":undefined}>{i.label}</span><em className="signal-tag">{i.kind==='digital'?'键':i.kind==='impulse'?'事件':'轴'}</em>
              <small>{displayKind(i)==='camera'?'按下触发':i.kind==='digital'?'数字量':i.kind==='stick'?'双轴':['axis','trigger'].includes(i.kind)?'单轴':categoryLabels[i.kind]}</small>
              {mapped.includes(i.id)&&<i title="已有映射">●</i>}
            </button>)}</div>
          </div>)}
        </section>;
      })}
      {!items.length && <p className="hint">此类别没有可用控件。</p>}
    </div>
  );
}

