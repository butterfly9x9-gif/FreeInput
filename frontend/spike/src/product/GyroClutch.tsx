import {useControlLayouts} from './useControlLayouts';
import {devices,names,inputControls} from './model';
import {NumberField} from './controls';
import type {Workspace} from './state';
export function GyroClutch({ws}:{ws:Workspace}) {
 useControlLayouts();const controls=inputControls(devices.find(d=>d.id===ws.draft.device)!);
 const c=ws.draft.gyroClutch??{mode:'none' as const,input:'',unipolar:false,direction:1,press:.5,release:.4};
 const choices=devices.find(d=>d.id===ws.draft.device)?.clutchControls??[];
 const selected=choices.find(x=>x.id===c.input);
 const edit=(patch:Partial<typeof c>)=>ws.edit(d=>{d.gyroClutch={...c,...patch}});
 return <div className="gyro-clutch"><h3>陀螺仪启停</h3>
 <label className="aim-select">控制方式<select aria-label="陀螺仪启停方式" value={c.mode} onChange={e=>edit({mode:e.target.value as typeof c.mode})}>
 <option value="none">不使用启停</option><option value="hold_off">按下关闭陀螺仪映射</option><option value="toggle">按下切换陀螺仪映射</option><option value="hold_on">按下打开陀螺仪映射</option></select></label>
 {c.mode!=='none'&&<><label className="aim-select">启停按键或轴<select aria-label="启停输入" value={c.input} onChange={e=>{const next=choices.find(x=>x.id===e.target.value);edit({input:e.target.value,unipolar:next?.unipolar??false})}}><option value="">请选择实体控件</option>{c.input&&!selected&&<option value={c.input}>已保存控件不可用 · {c.input}</option>}{choices.map(x=><option key={x.id} value={x.id}>{controls.find(c=>c.id===x.id||c.semantic===x.id)?.label??names[({cross:'Cross',circle:'Circle',square:'Square',triangle:'Triangle',create:'View',share:'View',options:'Menu',L2_analog:'L2',R2_analog:'R2',left_stick_click:'L3',right_stick_click:'R3'} as Record<string,string>)[x.id]??x.id]??x.label} · {x.kind==='axis'?'轴':'按键'}</option>)}</select></label>
 {selected?.kind==='axis'&&<><label className="aim-select">轴范围<select aria-label="启停轴范围" value={c.unipolar?'unipolar':String(c.direction)} onChange={e=>edit({unipolar:e.target.value==='unipolar',direction:e.target.value==='-1'?-1:1})}><option value="unipolar">单向轴 · 0–100%</option><option value="1">双向轴 · 正方向</option><option value="-1">双向轴 · 负方向</option></select></label><div className="aim-fields"><NumberField label="启停触发阈值" value={c.press*100} min={1} max={100} unit="%" onChange={v=>edit({press:v/100})}/><NumberField label="启停释放阈值" value={c.release*100} min={0} max={99} unit="%" onChange={v=>edit({release:v/100})}/></div>{c.release>=c.press&&<p role="alert">释放阈值必须低于触发阈值。</p>}</>}
 <p className="hint">{c.mode==='hold_off'?'按住期间关闭，松开恢复。':c.mode==='hold_on'?'仅按住期间开启，松开关闭。':'每次按下切换一次；启动或重载配置后默认开启。'} 仅控制陀螺仪映射，不影响此控件的普通映射或输入监看。轴越过触发阈值视为按下，低于或等于释放阈值后可再次触发。</p></>}
 </div>;
}
