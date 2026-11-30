import {Choice,NumberField} from './controls';
import type {Workspace} from './state';
import {filterFields,filterKind,filterOptions,storedModes,families,levelValues,validGroup,type FilterFamily} from './filterModel';
export * from './filterModel';
export function FilterTuning({ws,disabled}:{ws:Workspace;disabled:boolean}){
 const mode=ws.draft.gyro.filter,kind=filterKind(mode),t=ws.draft.filterTuning[kind];
 const none=mode==='Raw'||mode==='Observe',fields=filterFields.filter((_,i)=>kind==='combined'||i===15||(kind==='peak'?i>=10:i<10));
 const label=filterOptions[storedModes.indexOf(mode)]??'无';
 const setLevel=(n:number)=>ws.edit(d=>{d.filterTuning[kind]={...d.filterTuning[kind],level:Math.max(0,Math.min(100,Math.round(n))),curveVersion:2,custom:false,values:levelValues(n,kind,t.curveFamily==='joint'?'joint':'window')}});
 return <div className="filter-tuning">
 <Choice label="滤波类型" disabled={disabled} value={label} options={filterOptions} onChange={v=>ws.edit(d=>{d.gyro.filter=storedModes[filterOptions.indexOf(v)]})}/>
 {!none&&<>
 <Choice label="强度曲线" disabled={disabled} value={families[t.curveFamily==='joint'?'joint':'window']} options={Object.values(families)} onChange={v=>{const family=Object.entries(families).find(([,label])=>label===v)![0] as FilterFamily;ws.edit(d=>{d.filterTuning[kind]={...t,curveFamily:family,curveVersion:2,custom:false,values:levelValues(t.level,kind,family)}})}}/>
 <p className="hint">{t.curveFamily==='joint'?'多参数联动：同时调整观察窗口、记忆和运动识别参数。':'窗口联动：强度提高时扩大观察窗口与主运动时间尺度。'} 三条曲线在3%相同。</p>

 <label className="filter-advanced-toggle"><input type="checkbox" aria-label="滤波高级模式" checked={t.advanced} disabled={disabled} onChange={e=>ws.edit(d=>{d.filterTuning[kind].advanced=e.target.checked})}/>高级模式<span className="hint">直接调整{label}参数</span></label>
 {!t.advanced?<><NumberField label="滤波强度" value={t.level} min={0} max={100} step={1} unit="%" onChange={setLevel}/><div className="filter-scale"><span>0 · 最弱</span><span>100 · 更强</span></div><p className="hint">{t.custom?'当前为自定义参数；移动拖条将替换此类型的联动参数组。':''}0 为最弱，完全旁路请选择“无”。高强度可能削弱主动运动。</p><details className="filter-values"><summary>查看联动参数</summary><dl>{fields.map(([k,name,,,,,unit])=><div key={k}><dt>{name}</dt><dd>{Number(t.values[k].toPrecision(6))} {unit}</dd></div>)}</dl></details></>:
 <><p className="hint">手动编辑标为自定义；切换类型或关闭高级模式均保留当前参数。</p>
 <div className="filter-parameter-fields">{fields.map(([k,name,,min,max,step,unit])=><NumberField key={k} label={name} value={t.values[k]} min={min} max={max} step={step} unit={unit} onChange={v=>ws.edit(d=>{d.filterTuning[kind].values[k]=v;d.filterTuning[kind].custom=true})}/>)}</div>
 {!validGroup(t)&&<p role="alert">混合下限必须小于上限，且事件窗口／反向时间不能超过事件容量。</p>}
 <p className="hint">总修正上限随强度联动；不放大、不反向、零输入零输出；样本间隙 100ms。</p></>}
 </>}
 </div>;
}
