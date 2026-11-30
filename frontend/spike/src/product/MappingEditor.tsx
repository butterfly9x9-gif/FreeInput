import {useControlLayouts} from './useControlLayouts';
import {resolvePair} from './controlLayouts';
import {outputName} from "./outputName";
import {InputSnapshotScope} from './InputMonitor';
import {ringDefaults,partitionRing,type StickRing} from './stickRingModel';
import {StickRingEditor} from './StickRingEditor';
import {MappingSelectionSummary} from './MappingSelectionSummary';
import {StickDirections,directionDefaults} from './StickDirections';
import {RelationNavigator,type Relation} from "./RelationNavigator";
import {realBackend} from './runtimeMode';
import {Calibration360} from "./Calibration360";
import { useState, useEffect, useRef } from "react";
import { MappingPane, useMappingFocus } from "./MappingFocus";
import {
  ResizablePanelGroup,
  ResizablePanel,
  ResizableHandle,
} from "@/components/ui/resizable";
import { Button } from "@/components/ui/button";

import { FieldGroup } from "@/components/ui/field";
import { Choice, NumberField, Segments } from "./controls";
import { DeviceVisual } from "./DeviceVisual";
import { OutputPicker } from "./OutputPicker";
import { EntityList } from "./EntityList";
import { CaptureDialog } from "./CaptureDialog";
import { StickEditor } from "./StickEditor";
import {
  inputControls, mappingInputControls,
  behaviorNames,
  devices,
  names,
  type Behavior,
  type DirectionMap,
  type StickSettings,
  type TriggerSettings,
} from "./model";
import {
  inputKind as catalogInputKind,
  labelTarget,
  mappingSupport,
  targetInfo,
} from "./capabilities";
import type { Workspace } from "./state";
export function MappingEditor({ ws }: { ws: Workspace }) {
  useControlLayouts();
  const inputKind=(id:string)=>catalogInputKind(id,ws.draft.device);
  const inputName=(id:string)=>mappingInputControls(devices.find(d=>d.id===ws.draft.device)!).find(c=>c.id===id)?.label??resolvePair(id,devices.find(d=>d.id===ws.draft.device)?.controls??[])?.label??names[id]??id;
  const [cameraDegrees,setCameraDegrees]=useState(90);
  const [input, setInput] = useState(""),
    [target, setTarget] = useState(""),
    [type, setType] = useState<Behavior["type"]>("press"),
    [ms, setMs] = useState(200),
    [chord, setChord] = useState("L1"),
    [parameter, setParameter] = useState(50),
    [filter, setFilter] = useState("all"),
    [capture, setCapture] = useState("");
  const {
    focus,
    manual,
    narrow,
    moving,
    group,
    zoom,
    resizeManually,
    inputCollapsed,
    outputCollapsed,
  } = useMappingFocus();
  const defaults = () => ({
    inner: ws.draft.stick.inner,
    outer: ws.draft.stick.outer,
    points: structuredClone(ws.draft.stick.points),
  });
  const [stick, setStick] = useState<StickSettings>(defaults),
    [trigger, setTrigger] = useState<TriggerSettings>({
      start: 10,
      end: 95,
      hysteresis: 3,
    });
  function resetParameters() {
    setStick(defaults());
    setTrigger({ start: 10, end: 95, hysteresis: 3 });
    setParameter(50);setCameraDegrees(90);
  }
  const [direction,setDirection]=useState<DirectionMap>(()=>directionDefaults('four')),[directionSector,setDirectionSector]=useState(0);
  const directionRelations:Relation[]=Object.entries(ws.draft.stickDirections??{}).filter(([,v])=>v.enabled).flatMap(([input,v])=>v.sectors.filter(s=>s.target).map(s=>({input,b:{id:`direction-${input}-${s.id}`,type:'press' as const,ms:0,target:s.target,directionSector:s.id}})));
  const [ringOpen,setRingOpen]=useState(false);
  const ringRelations:Relation[]=Object.entries(ws.draft.stickRings??{}).filter(([,r])=>r.enabled).flatMap(([input,r])=>r.sectors.filter(s=>s.target).map(s=>({input,b:{id:`ring-${input}-${s.id}`,type:'press' as const,ms:0,target:s.target,ringSector:s.id}})));
  const allRelations=Object.entries(ws.draft.buttons).flatMap(([input,bs])=>bs.map(b=>({input,b}))).concat(directionRelations,ringRelations);
  const rows=allRelations.filter(r=>r.input===input).map(r=>r.b);
  const active=rows.filter(b=>b.ringSector===undefined).find(b=>b.target===target&&b.type===type&&(type!=="chord"||(b.chord||"L1")===chord));
  const support=mappingSupport(input,target,ws.draft.output,ws.draft.device);
  const destinations=[...Object.values(ws.draft.stickDirections??{}).filter(v=>v.enabled).flatMap(v=>v.sectors.map(s=>s.target)),...allRelations.map(r=>r.b.target),...(ws.draft.gyroEnabled?[ws.draft.routes[ws.draft.gyro.module]]:[]),...(ws.draft.touch?(ws.draft.touchRegions?.flatMap(r=>r.actions.flatMap(a=>a.mode==='directional'?Object.values(a.directions??{}):[a.target]))??Object.values(ws.draft.routes.touch)):[])];
  const categories=new Set(destinations.map(t=>t.split(':')[0]));
  const outputTitle=[ws.draft.output==='仅键鼠'?'':outputName(ws.draft.output),categories.has('key')?'键盘':'',categories.has('mouse')?'鼠标':''].filter(Boolean).join(' + ')||'无';
  const directional=support.level==='direction';
  function loadDirection(id:string,destination:string,sector?:number){
    const cfg=structuredClone(ws.draft.stickDirections?.[id]??directionDefaults('four'));
    setDirection(cfg);setDirectionSector(sector===undefined?Math.max(0,cfg.sectors.findIndex(s=>s.target===destination)):Math.max(0,cfg.sectors.findIndex(s=>s.id===sector)));
  }
  function selectTarget(v:string,stay=false){
    setRingOpen(false);
    loadDirection(input,v);
    setTarget(v);const existing=rows.find(b=>b.target===v&&b.type===type)??rows.find(b=>b.target===v);
    if(existing)editBehavior(input,existing);else{resetParameters();setType('press');setMs(200)}
    if(!stay)zoom('output');
  }
  const availableInputs = mappingInputControls(devices.find(d=>d.id===ws.draft.device)!)
    .map(c=>c.id).filter(n=>n!=='Touch')
    .filter(n=>filter==='all'||inputKind(n)===filter||(filter==='stick'&&inputKind(n)==='axis')||(filter==='trigger'&&inputControls(devices.find(d=>d.id===ws.draft.device)!).find(c=>c.id===n)?.role==='trigger'));
  function selectInput(id:string,stay=false){
    setRingOpen(false);
    loadDirection(id,target);
    setInput(id);const existing=(ws.draft.buttons[id]||[]).find(b=>b.target===target&&b.type===type)??(ws.draft.buttons[id]||[]).find(b=>b.target===target);
    if(existing)editBehavior(id,existing);else{resetParameters();setType('press');setMs(200)}
    if(!stay)zoom('input');
  }
  function editBehavior(id: string, b: Behavior) {
    setRingOpen(b.ringSector!==undefined);if(b.ringSector!==undefined)setComposerOpen(true);
    loadDirection(id,b.target,b.directionSector);
    setInput(id);
    setTarget(b.target);
    setType(b.type);
    setMs(b.ms);setCameraDegrees(b.cameraDegrees??90);
    setChord(b.chord || "L1");
    setParameter(b.conversion?.threshold ?? 50);
    setStick({...structuredClone(b.stickOutput ?? defaults()),...(ws.draft.stickRings?.[id]?.enabled&&/^pad:(left|right)-stick(?:-[xy])?$/.test(b.target)?{outer:ws.draft.stickRings[id].inner}:{})});
    setTrigger(
      structuredClone(
        b.triggerOutput ?? {
          start: b.conversion?.threshold ?? 10,
          end: Math.max(95, (b.conversion?.threshold ?? 10) + 1),
          hysteresis: 3,
        },
      ),
    );
  }
  function assign() {
    if (!input || support.level === "blocked") return;
    if(directional){
      ws.edit(d=>{const cfg=structuredClone(direction);cfg.enabled=true;cfg.sectors[directionSector].target=target;(d.stickDirections??={})[input]=cfg});
      setDirection(v=>{const n=structuredClone(v);n.enabled=true;n.sectors[directionSector].target=target;return n});
      ws.setNotice('已建立方向映射，保存并编译后可应用');return;
    }
    const id = active?.id || crypto.randomUUID();
    ws.edit((d) => {
      const a = (d.buttons[input] ??= []);
      const b: Behavior = {
        id,
        type: inputKind(input) === "digital" ? type : "press",
        target,
        ms,
        ...(["mouse:angle","mouse:center"].includes(target)?{cameraDegrees}:{}),
        ...(["stick","axis"].includes(inputKind(input))
          ? { stickOutput: {...structuredClone(stick),...(analogStickTarget(target)&&ws.draft.stickRings?.[input]?.enabled?{outer:ws.draft.stickRings[input].inner}:{})} }
          : {}),
        ...(inputKind(input) === "trigger"
          ? { triggerOutput: structuredClone(trigger) }
          : {}),
        ...(type === "chord" ? { chord } : {}),
        ...(support.level === "parameter"
          ? {
              conversion: {
                kind: inputKind(input) === "trigger" ? "threshold" : "speed",
                threshold:
                  inputKind(input) === "trigger" ? trigger.start : parameter,
              },
            }
          : {}),
      };
      const i = a.findIndex((x) => x.id === id);
      if (i < 0) a.push(b);
      else a[i] = b;
    });
    ws.setNotice(
      active ? "已更新此映射，其余行为保持不变" : (realBackend?"已建立映射草稿，保存并编译后可应用":"已建立新的原型映射"),
    );
  }
  async function captureInput(){if("preview" in ws&&!['running','preview'].includes(ws.session.state))await ws.preview();setCapture("input")}
  function beginMapping(){
    if(!input){zoom("input",true);alert("请先点选或识别一个实体输入，已选的输出目标会保留。");return;}
    if(target&&support.level!=="blocked"){assign();return;}
    if(!target){zoom("output",true);alert("请在输出侧选择目标，再确认建立映射关系。");}
  }
  function removeRelation(r:Relation){
    if(r.b.ringSector!==undefined){ws.edit(d=>{const sector=d.stickRings?.[r.input]?.sectors.find(s=>s.id===r.b.ringSector);if(sector)sector.target=''});
    }else if(r.b.directionSector!==undefined){
      const cfg=structuredClone(ws.draft.stickDirections![r.input]);
      const sector=cfg.sectors.find(s=>s.id===r.b.directionSector);if(sector)sector.target='';
      ws.edit(d=>{d.stickDirections![r.input]=cfg});
      if(r.input===input)setDirection(cfg);
    }else ws.edit(d=>{d.buttons[r.input]=d.buttons[r.input].filter(b=>b.id!==r.b.id)});
    ws.setNotice('已删除这一条映射；其他关系保持不变');
  }
  const navigator=(side:'input'|'output')=><RelationNavigator device={ws.draft.device} key={side+':'+(side==='input'?target:input)} {...{side,input,target,output:ws.draft.output,relations:allRelations}} onSelect={id=>side==='input'?selectInput(id,true):selectTarget(id,true)} onEdit={r=>editBehavior(r.input,r.b)} onRemove={removeRelation}/>;
  const [composerOpen,setComposerOpen]=useState(false);
  const introduced=useRef(false);
  const ready=!!input&&!!target;
  useEffect(()=>{if(ready&&directional)setComposerOpen(true)},[input,target,directional]);
  useEffect(()=>{if(ready&&!introduced.current){introduced.current=true;setComposerOpen(true)}if(!ready)setComposerOpen(false)},[ready]);
  useEffect(()=>{const dismiss=(e:PointerEvent)=>{if(!(e.target as Element).closest('.shared-mapping-composer,.mapping-selection-summary,[role="dialog"],[role="listbox"],[data-radix-popper-content-wrapper]'))setComposerOpen(false)};document.addEventListener('pointerdown',dismiss);return()=>document.removeEventListener('pointerdown',dismiss)},[]);
  const selectionSummary=ready&&composerOpen&&['stick','axis'].includes(inputKind(input));
  const analogStickTarget=(v:string)=>/^pad:(left|right)-stick(?:-[xy])?$/.test(v);
  const analogSettings=analogStickTarget(target)?stick:(ws.draft.buttons[input]?.find(b=>analogStickTarget(b.target))?.stickOutput??defaults());
  const ringValue=ws.draft.stickRings?.[input]??{...ringDefaults(),inner:directional?Math.min(99,direction.outer??80):Math.min(99,analogSettings.outer),sectors:directional?partitionRing(direction.sectors.map(s=>({...s,target:''}))):ringDefaults().sectors};
  function changeRing(r:StickRing){
    const minInner=Math.max(0,...(ws.draft.buttons[input]??[]).filter(b=>analogStickTarget(b.target)).map(b=>(b.stickOutput??defaults()).inner+1),analogStickTarget(target)?stick.inner+1:0);
    r={...r,inner:Math.max(minInner,Math.min(r.inner,r.outer-1))};r.outer=Math.max(r.outer,r.inner+1);
    if(analogStickTarget(target)&&r.enabled)setStick(v=>({...v,outer:r.inner}));
    ws.edit(d=>{(d.stickRings??={})[input]=r;if(r.enabled)for(const b of d.buttons[input]??[])if(analogStickTarget(b.target))b.stickOutput={...(b.stickOutput??defaults()),outer:r.inner}});
  }
  function changeStick(s:StickSettings){setStick(s);const r=ws.draft.stickRings?.[input];if(analogStickTarget(target)&&r?.enabled)changeRing({...r,inner:Math.min(99,s.outer),outer:Math.max(r.outer,Math.min(100,s.outer+1))})}
  const editingSummary=(side:'input'|'output')=><MappingSelectionSummary {...{side,input,target,device:ws.draft.device,output:ws.draft.output,relations:allRelations}} wide={side==='input'?!inputCollapsed:!outputCollapsed} onEdit={editBehavior}/>;
  const relationEditor=<details className="mapping-composer" open={ready&&composerOpen} onClick={e=>e.stopPropagation()}>
    <summary aria-disabled={!ready} onClick={e=>{e.preventDefault();if(ready)setComposerOpen(!composerOpen)}}>建立映射关系 <span>{input ? inputName(input) : "待选输入"} → {target ? labelTarget(target,ws.draft.output) : "待选输出"}</span></summary>
    <div className="composer-scroll">
      {inputKind(input)==='stick'&&<details className="stick-ring-section" open={ringOpen} onToggle={e=>setRingOpen(e.currentTarget.open)}><summary>外环区域 · 额外映射{ws.draft.stickRings?.[input]?.enabled?' · 已启用':''}</summary><StickRingEditor key={input} value={ringValue} device={ws.draft.device} input={input} output={ws.draft.output} onChange={changeRing}/></details>}

              <div className="behavior-context">
                <h3>{active ? "编辑已有关系" : "建立映射关系"}</h3>
                <p>
                  {input ? inputName(input) : "未选择输入"} →{" "}
                  {labelTarget(target, ws.draft.output)}
                </p>
                {directional&&<StickDirections value={direction} output={ws.draft.output} target={target} selected={directionSector} onSelect={setDirectionSector} onChange={setDirection}/>}
                <FieldGroup>
                  {input && inputKind(input) === "digital" && (
                    <>
                      <Choice
                        label="触发行为"
                        value={behaviorNames[type]}
                        options={Object.values(behaviorNames)}
                        onChange={(v) => {
                          const kind=Object.entries(behaviorNames).find(([,label])=>label===v)![0] as Behavior["type"];
                          const existing=rows.find(b=>b.target===target&&b.type===kind);
                          if(existing)editBehavior(input,existing);else{setType(kind);setMs(200)}
                        }}
                      />
                      <Choice
                        label="行为关系"
                        value={
                          ws.draft.exclusive[input] ? "互斥手势" : "独立触发"
                        }
                        options={["互斥手势", "独立触发"]}
                        onChange={(v) =>
                          ws.edit((d) => {
                            d.exclusive[input] = v === "互斥手势";
                          })
                        }
                        help={
                          ws.draft.exclusive[input]
                            ? "普通短按为释放后确认；有双击时再等待判定窗口。"
                            : "普通按下即时生效，高级行为可以叠加。"
                        }
                      />
                    </>
                  )}
                  {inputKind(input) === "digital" &&
                    ["hold", "double", "chord"].includes(type) && (
                      <NumberField
                        label={
                          type === "hold"
                            ? "长按阈值"
                            : type === "double"
                              ? "双击间隔（释放到再次按下）"
                              : "组合窗口"
                        }
                        value={ms}
                        min={1}
                        max={2000}
                        unit="ms"
                        onChange={setMs}
                      />
                    )}
                  {inputKind(input) === "digital" && type === "chord" && (
                    <Choice
                      label="组合成员"
                      value={chord}
                      options={Object.keys(names).filter(
                        (n) =>
                          n !== input &&
                          inputKind(n) === "digital" &&
                          n !== "Touch",
                      )}
                      onChange={setChord}
                    />
                  )}
                  {support.level === "parameter" &&
                    inputKind(input) === "stick" &&
                    !["mouse:flick","mouse:snap"].includes(target) && (
                      <NumberField
                        label={
                          inputKind(input) === "trigger"
                            ? "触发阈值"
                            : "移动速度"
                        }
                        value={parameter}
                        min={1}
                        max={inputKind(input) === "trigger" ? 99 : 1000}
                        unit={
                          inputKind(input) === "trigger"
                            ? "%"
                            : (realBackend?"counts/s":"counts/s（示例）")
                        }
                        onChange={setParameter}
                      />
                    )}
                </FieldGroup>
                {["stick","axis"].includes(inputKind(input)) &&
                  support.level !== "blocked" && !directional &&
                  target && (
                    <div
                      className="output-parameters"
                      data-kind="stick"
                      key={input + target + (active?.id ?? type)}
                    >
                      <div className="parameter-caption">
                        <strong>
                          {["mouse:flick","mouse:snap"].includes(target)
                            ? "Flick 转向"
                            : target === "mouse:move"
                              ? "鼠标移动响应"
                              : "虚拟摇杆响应"}
                        </strong>

                      </div>
                      {["mouse:flick","mouse:snap"].includes(target) && <Calibration360 ws={ws}/>}
                      <StickEditor
                        value={{...stick,...(analogStickTarget(target)&&ws.draft.stickRings?.[input]?.enabled?{outer:ws.draft.stickRings[input].inner}:{}),flickTuning:{snap:80,sweep:70,releaseSpeed:2.5,inner:50,outer:90,...stick.flickTuning,snapOnly:target==="mouse:snap"}}}
                        onChange={changeStick}
                        flick={["mouse:flick","mouse:snap"].includes(target)}
                      />
                    </div>
                  )}
                {inputKind(input) === "trigger" &&
                  support.level !== "blocked" && !directional &&
                  target && (
                    <div className="output-parameters" data-kind="trigger">
                      <div className="parameter-caption">
                        <strong>
                          {targetInfo(target, ws.draft.output)?.kind ===
                          "trigger"
                            ? "模拟行程重映射"
                            : "区间数字触发"}
                        </strong>

                      </div>
                      <FieldGroup>
                        <NumberField
                          label="触发起点"
                          value={trigger.start}
                          min={0}
                          max={trigger.end - 1}
                          unit="%"
                          onChange={(v) =>
                            setTrigger((t) => ({
                              ...t,
                              start: v,
                              hysteresis: Math.min(t.hysteresis, v),
                            }))
                          }
                        />
                        <NumberField
                          label="完全触发位置"
                          value={trigger.end}
                          min={trigger.start + 1}
                          max={100}
                          unit="%"
                          onChange={(v) =>
                            setTrigger((t) => ({ ...t, end: v }))
                          }
                        />
                        <NumberField
                          label="释放迟滞"
                          value={trigger.hysteresis}
                          min={0}
                          max={trigger.start}
                          unit="%"
                          onChange={(v) =>
                            setTrigger((t) => ({ ...t, hysteresis: v }))
                          }
                        />
                      </FieldGroup>
                      <div className="trigger-range">
                        <span
                          style={{
                            left: trigger.start + "%",
                            right: 100 - trigger.end + "%",
                          }}
                        />
                      </div>
                      <p className="hint">
                        有效区间 {trigger.start}–{trigger.end}
                        %；仅在确认更新关系后保存。生产阈值与迟滞由后续配置编译器处理。
                      </p>
                    </div>
                  )}
                {["mouse:angle","mouse:center"].includes(target)&&<section><h3>{target==='mouse:angle'?'旋转角度':'视角回中'}</h3><Calibration360 ws={ws}/>{target==='mouse:angle'?<NumberField label="水平旋转角度" value={cameraDegrees} min={-3600} max={3600} unit="°" onChange={setCameraDegrees}/>:<p className="hint">快速回中：向上 100° 后向下 45°，按共用 360° count 换算。</p>}</section>}
                <p
                  className={
                    "hint " + (support.level === "blocked" ? "warning" : "")
                  }
                >
                  {support.text}
                </p>

              </div>
    </div>
    <div className="toolbar"><Button disabled={!!input&&!!target&&support.level==='blocked'} onClick={beginMapping}>建立映射关系</Button></div>
  </details>;
  return (
    <>
      <div className="mapping-heading">
        <div>
          <h1>基础映射</h1>
          <p className="muted">先选输入或先选输出均可；确认两端后建立映射。</p>
        </div>
        <Segments
          label="面板聚焦"
          value={focus}
          onChange={(v) => zoom(v, true)}
          items={[
            { value: "input", label: "输入优先" },
            { value: "balanced", label: "均衡" },
            { value: "output", label: "输出优先" },
          ]}
        />
      </div>
      <div
        className={"bidirectional focus-workspace " + (narrow ? "stacked" : "")}
        data-selection-summary={selectionSummary}
        data-moving={moving}
        data-focus={focus}
        data-manual={manual}
      >
        {manual && (
          <p className="manual-layout-note">
            手动布局 · 点击上方聚焦按钮恢复自动展开
          </p>
        )}
        <ResizablePanelGroup
          orientation={narrow ? "vertical" : "horizontal"}
          groupRef={group}
          defaultLayout={{ input: 50, output: 50 }}
        >
          <ResizablePanel
            id="input"
            style={{
              overflow: "visible",
              maxHeight: "none",
              touchAction: "pan-y",
            }}
            minSize={narrow ? "160px" : "25%"}
          >
            <InputSnapshotScope device={ws.draft.device}><MappingPane
              moving={moving}
              action={!selectionSummary&&inputCollapsed ? <Button onClick={captureInput}>识别实体输入</Button> : undefined}
              side="input"
              collapsed={inputCollapsed||selectionSummary}
              focused={focus === "input"}
              onFocus={() => {if(selectionSummary){setComposerOpen(false);zoom("input",true)}else zoom("input")}}
              summary={selectionSummary?editingSummary("input"):navigator("input")}
            >
              <header className="side-heading">
                <div>
                  <small>
                    实体输入
                  </small>
                  <h2>
                    {ws.selectedDevice
                      ? devices.find(d=>d.id===ws.draft.device)?.name ?? "未知设备"
                      : "离线编辑"}
                  </h2>
                </div>
              </header>
              <div className="mapping-category-tools"><Segments
                label="输入类别"
                value={filter}
                onChange={setFilter}
                items={[
                  { value: "all", label: "全部" },
                  { value: "digital", label: "按键" },
                  { value: "stick", label: "摇杆" },
                  { value: "trigger", label: "扳机" },
                ]}
              />
              <Button variant="outline" className="capture-tool" onClick={e=>{e.stopPropagation();void captureInput()}}>◎ 识别实体输入</Button></div>
              <DeviceVisual
                device={ws.draft.device}
                selected={/^(LS|RS)[XY]$/.test(input)?input.slice(0,2):input}
                allowed={availableInputs}
                mapped={[...new Set(allRelations.map(r=>/^(LS|RS)[XY]$/.test(r.input)?r.input.slice(0,2):r.input))]}
                onSelect={selectInput}
              />

              <EntityList
                label="实体控件列表"
                hierarchical
                items={availableInputs.map((id) => ({
                  id,
                  label: inputName(id),
                  kind: inputKind(id),
                  role: inputControls(devices.find(d=>d.id===ws.draft.device)!).find(c=>c.id===id)?.role,
                }))}
                value={input}
                onSelect={selectInput}
                mapped={[...new Set(allRelations.map(r=>r.input))]}
              />
              {input && !availableInputs.includes(input) && (
                <p className="hint">
                  已保留 {inputName(input)} 的选择；当前类别将其隐藏。
                </p>
              )}

              <div className="canvas-legend">
                <span>○ 可选择</span>
                <span>● 已有映射</span>
                <span>◉ 当前输入</span>
              </div>
            </MappingPane></InputSnapshotScope>
          </ResizablePanel>
          <ResizableHandle
            withHandle
            aria-label="调整输入输出区域比例"
            onPointerDown={resizeManually}
            onKeyDown={(e) => {
              if (e.key.startsWith("Arrow")) resizeManually();
            }}
          />
          <ResizablePanel
            id="output"
            style={{
              overflow: "visible",
              maxHeight: "none",
              touchAction: "pan-y",
            }}
            minSize={narrow ? "160px" : "25%"}
          >
            <MappingPane
              moving={moving}
              action={!selectionSummary&&outputCollapsed ? <Button onClick={() => setCapture("target")}>录入映射目标</Button> : undefined}

              side="output"
              collapsed={outputCollapsed||selectionSummary}
              focused={focus === "output"}
              onFocus={() => {if(selectionSummary){setComposerOpen(false);zoom("output",true)}else zoom("output")}}
              summary={selectionSummary?editingSummary("output"):navigator("output")}
            >
              <header className="side-heading">
                <div>
                  <small>
                    输出配置
                  </small>
                  <h2>{outputTitle}</h2>
                </div>

              </header>
              <OutputPicker
                captureAction={<Button variant="outline" className="capture-tool" onClick={e=>{e.stopPropagation();setCapture("target")}}>⌖ 录入映射目标</Button>}
                output={ws.draft.output}
                value={target}
                inputType={inputKind(input)}
                mapped={allRelations.map(r=>r.b.target)}
                onSelect={selectTarget}
              />

            </MappingPane>
          </ResizablePanel>
        </ResizablePanelGroup>
      </div>
      <section className="shared-mapping-composer" aria-label="建立映射关系">{relationEditor}</section>
      {capture && (
        <CaptureDialog
          device={ws.draft.device}
          kind={capture}
          output={ws.draft.output}
          onClose={() => setCapture("")}
          onConfirm={(id) => {
            if (capture === "input") {
              setFilter("all");
              selectInput(id,true);
            } else selectTarget(id,true);
          }}
        />
      )}
    </>
  );
}
