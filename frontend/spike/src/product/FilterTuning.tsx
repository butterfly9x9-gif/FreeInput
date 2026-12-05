import {Choice,NumberField} from './controls';
import type {Workspace} from './state';
import {filterFields,independentFilters,independentMode,setIndependentLevel,validModules,type ModuleKind,type FilterModules} from './filterModel';
export * from './filterModel';
export function FilterTuning({ws,disabled}:{ws:Workspace;disabled:boolean}){
 const settings=independentFilters(ws.draft.filterTuning,ws.draft.gyro.filter);
 const edit=(fn:(m:FilterModules)=>void)=>ws.edit(d=>{const m=structuredClone(independentFilters(d.filterTuning,d.gyro.filter));fn(m);delete m.retiredV2;d.filterTuning.modules=m;d.gyro.filter=independentMode(m)});
 const shared=(key:keyof FilterModules['shared'],v:number)=>edit(m=>{m.shared[key]=v;for(const k of ['wdp','peak'] as const){m[k].v1.custom=true;m[k].v2.custom=true}});
 return <fieldset className="filter-tuning" disabled={disabled}>
 {settings.retiredV2?.length&&<p role="status" className="hint">旧版滤波已停用，已恢复配置中保存的现版参数；旧版参数仍保留在配置文件中供回顾。共用修正上限保持原值，可在下方调整。</p>}
 {(['wdp','peak'] as ModuleKind[]).map(kind=>{
  const item=settings[kind],title=kind==='wdp'?'WDP自适应意图判断':'PEAKSTOP减速停枪识别',t=item.v1;
  const fields=filterFields.filter((_,i)=>kind==='wdp'?i<10:i>=10&&i<15);
  return <section className="filter-module" key={kind}>
   <Choice label={title} disabled={disabled} value={item.version?'开启':'关闭'} options={['关闭','开启']} onChange={v=>edit(m=>{m[kind].version=v==='关闭'?0:1})}/>
   {!!item.version&&<>
    <label className="filter-advanced-toggle"><input type="checkbox" aria-label={title+'高级模式'} checked={t.advanced} onChange={e=>edit(m=>{m[kind].v1.advanced=e.target.checked})}/>高级模式</label>
    {!t.advanced?<>
     <NumberField label={title+'强度'} value={Number(t.level.toPrecision(6))} min={0} max={100} step={.1} unit="%" onChange={n=>edit(m=>setIndependentLevel(m,kind,n))}/>
     <div className="filter-scale"><span>0 · 最弱</span><span>100 · 更强</span></div>
     <p className="hint">0 为最弱，完全旁路请选择关闭。</p>
     {t.custom&&<p className="hint">包含自定义或共用参数调整；移动滑条将重新设置联动参数。</p>}
     <details className="filter-values"><summary>查看联动参数</summary><dl>{fields.map(([k,label,,,,,unit])=><div key={k}><dt>{label}</dt><dd>{Number(t.values[k].toPrecision(6))} {unit}</dd></div>)}</dl></details>
    </>:<div className="filter-parameter-fields">{fields.map(([k,label,,min,max,step,unit])=><NumberField key={k} label={label} value={t.values[k]} min={min} max={k==='reference_speed'?2000:['strength_limit','peak_limit'].includes(k)?.99:k==='base_tau'?500:max} step={step} unit={unit} onChange={v=>edit(m=>{const g=m[kind].v1;g.values[k]=v;g.custom=true})}/>)}</div>}
   </>}
  </section>;
 })}
 {(!!settings.wdp.version||!!settings.peak.version)&&<details className="filter-values"><summary>共用参数</summary>
  <NumberField label="总修正上限（共用）" value={settings.shared.correction_limit} min={.001} max={.99} step={.001} onChange={v=>shared('correction_limit',v)}/>
 </details>}
 {!validModules(settings)&&<p role="alert">滤波参数无效</p>}
 </fieldset>;
}
