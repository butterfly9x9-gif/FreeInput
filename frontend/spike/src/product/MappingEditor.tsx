import {useMappingViewport} from './useMappingViewport';
import {ControlDeadzoneFields} from './ControlDeadzoneFields';
import {reachableLimits} from './regionGeometry';
import {MappingRegionVisual,AxisRegionVisual} from './MappingRegionVisual';
import {AxisMappingSettings,defaultAxisMapping,type AxisMapping} from './AxisMappingSettings';
import {CardHeading} from './CardHeading';
import {ButtonBehaviorSettings} from './ButtonBehaviorSettings';
import {useControlLayouts} from './useControlLayouts';
import {resolvePair} from './controlLayouts';
import {outputName} from "./outputName";
import {InputSnapshotScope} from './InputMonitor';
import {ringDefaults,partitionRing,type StickRing} from './stickRingModel';
import {StickRingEditor} from './StickRingEditor';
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
  useMappingViewport();
  const inputKind=(id:string)=>catalogInputKind(id,ws.draft.device);
  const inputName=(id:string)=>mappingInputControls(devices.find(d=>d.id===ws.draft.device)!).find(c=>c.id===id)?.label??resolvePair(id,devices.find(d=>d.id===ws.draft.device)?.controls??[])?.label??names[id]??id;
  const [region,setRegion]=useState({inner:0,outer:100,center:0,width:360});
  const [addingRegion,setAddingRegion]=useState(false);
  const [axisMapping,setAxisMapping]=useState<AxisMapping>(defaultAxisMapping);
  const [cameraDegrees,setCameraDegrees]=useState(90);
  const [wheelSteps,setWheelSteps]=useState(1);
  const replacement=useRef<string|null>(null);
  const [input, setInput] = useState(""),
    [target, setTarget] = useState(""),
    [type, setType] = useState<Behavior["type"]>("press"),
    [ms, setMs] = useState(200),
    [chord, setChord] = useState(""),
    [chordMode,setChordMode]=useState<NonNullable<Behavior["chordMode"]>>("held"),
    [chordMatch,setChordMatch]=useState<NonNullable<Behavior["chordMatch"]>>("all"),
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
  const scalar=(id:string)=>['axis','trigger'].includes(inputKind(id));
  function axisDefaults(id:string):AxisMapping {
    const device=devices.find(d=>d.id===ws.draft.device);
    const c=device?.controls?.find(c=>c.id===id)??resolvePair(id,device?.controls??[])??(device?inputControls(device).find(c=>c.id===id):undefined);
    const oneWay=c?.unipolar||c?.kind==='trigger'||c?.semantic?.endsWith('_trigger')||device?.clutchControls?.find(c=>c.id===id)?.unipolar;
    return {...defaultAxisMapping(),domain:oneWay?'unipolar':'signed'};
  }
  function resetParameters(id=input) {
    setRegion({inner:0,outer:100,center:0,width:360});
    setStick(structuredClone(ws.draft.controlResponses?.[id]??defaults()));
    setTrigger({ start: 10, end: 95, hysteresis: 3 });
    setAxisMapping(axisDefaults(id));setParameter(50);setCameraDegrees(90);setWheelSteps(1);
  }
  const [direction,setDirection]=useState<DirectionMap>(()=>directionDefaults('four')),[directionSector,setDirectionSector]=useState(0);
  const directionRelations:Relation[]=Object.entries(ws.draft.stickDirections??{}).filter(([,v])=>v.enabled).flatMap(([input,v])=>v.sectors.filter(s=>s.target).map(s=>({input,b:{id:`direction-${input}-${s.id}`,type:'press' as const,ms:0,target:s.target,directionSector:s.id}})));
  const [ringOpen,setRingOpen]=useState(false);
  const ringRelations:Relation[]=Object.entries(ws.draft.stickRings??{}).filter(([,r])=>r.enabled).flatMap(([input,r])=>r.sectors.filter(s=>s.target).map(s=>({input,b:{id:`ring-${input}-${s.id}`,type:'press' as const,ms:0,target:s.target,ringSector:s.id}})));
  const allRelations=Object.entries(ws.draft.buttons).flatMap(([input,bs])=>bs.map(b=>({input,b}))).concat(directionRelations,ringRelations,Object.entries(ws.draft.regionDrafts??{}).flatMap(([input,bs])=>bs.map(b=>({input,b}))));
  const rows=allRelations.filter(r=>r.input===input).map(r=>r.b);
  const active=replacement.current?rows.find(b=>b.id===replacement.current):rows.filter(b=>b.ringSector===undefined).find(b=>b.target===target&&b.type===type&&(type!=="chord"||(b.chord||"L1")===chord));
  const chordMembers=mappingInputControls(devices.find(d=>d.id===ws.draft.device)!).filter(c=>c.id!==input&&c.id!=='Touch'&&c.kind==='digital');
  const support=mappingSupport(input,target,ws.draft.output,ws.draft.device);
  const destinations=[...Object.values(ws.draft.stickDirections??{}).filter(v=>v.enabled).flatMap(v=>v.sectors.map(s=>s.target)),...allRelations.map(r=>r.b.target),...(ws.draft.gyroEnabled?[ws.draft.routes[ws.draft.gyro.module]]:[]),...(ws.draft.touch?(ws.draft.touchRegions?.flatMap(r=>r.actions.flatMap(a=>a.mode==='directional'?Object.values(a.directions??{}):[a.target]))??Object.values(ws.draft.routes.touch)):[])];
  const categories=new Set(destinations.map(t=>t.split(':')[0]));
  const outputTitle=[ws.draft.output==='仅键鼠'?'':outputName(ws.draft.output),categories.has('key')?'键盘':'',categories.has('mouse')?'鼠标':''].filter(Boolean).join(' + ')||'无';
  const directional=!!replacement.current?.startsWith('direction-');
  function loadDirection(id:string,destination:string,sector?:number){
    const cfg=structuredClone(ws.draft.stickDirections?.[id]??directionDefaults('four'));
    setDirection(cfg);setDirectionSector(sector===undefined?Math.max(0,cfg.sectors.findIndex(s=>s.target===destination)):Math.max(0,cfg.sectors.findIndex(s=>s.id===sector)));
  }
  function selectTarget(v:string,stay=false){
    if(addingRegion){setTarget(v);setAddingRegion(false);setRingOpen(false);setComposerOpen(true);return;}
    if(stay&&(scalar(input)||inputKind(input)==='stick')){replacement.current=crypto.randomUUID();resetParameters();setTarget(v);setType('press');setMs(200);setComposerOpen(true);return;}

    replacement.current=null;setRingOpen(false);
    if(!stay && target){
      const relation=allRelations.find(r=>r.b.target===v);
      if(relation)editBehavior(relation.input,relation.b);else{setInput('');setTarget(v);resetParameters();setType('press');setMs(200)}
    }else{
      if(!(stay&&directional))loadDirection(input,v);setTarget(v);
      const existing=rows.find(b=>b.target===v);
      if(existing)editBehavior(input,existing);else{resetParameters();setType('press');setMs(200)}
    }
    setComposerOpen(true);if(!stay)zoom('output');
  }
  const availableInputs = mappingInputControls(devices.find(d=>d.id===ws.draft.device)!)
    .map(c=>c.id).filter(n=>n!=='Touch')
    .filter(n=>filter==='all'||inputKind(n)===filter||(filter==='stick'&&inputKind(n)==='axis')||(filter==='trigger'&&inputControls(devices.find(d=>d.id===ws.draft.device)!).find(c=>c.id===n)?.role==='trigger'));
  function selectInput(id:string,stay=false){
    if(stay&&(scalar(id)||inputKind(id)==='stick')){replacement.current=crypto.randomUUID();setInput(id);resetParameters(id);setType('press');setMs(200);setAddingRegion(false);setRingOpen(false);setComposerOpen(true);return;}
    setAddingRegion(false);
    replacement.current=null;setRingOpen(false);
    const existing=allRelations.find(r=>r.input===id&&(!stay||r.b.target===target));
    if(existing)editBehavior(id,existing.b);
    else{setInput(id);if(!stay&&input)setTarget('');resetParameters(id);setType('press');setMs(200);loadDirection(id,stay?target:'')}
    setComposerOpen(true);if(!stay)zoom('input');
  }
  function editBehavior(id: string, b: Behavior) {
    setRegion(b.region??{inner:0,outer:100,center:0,width:360});setAddingRegion(!b.target);
    setRingOpen(b.ringSector!==undefined);setComposerOpen(true);
    loadDirection(id,b.target,b.directionSector);
    setInput(id);
    setAxisMapping({...axisDefaults(id),...b.axisMapping,whole:b.axisMapping?.whole??false,domain:axisDefaults(id).domain,range:b.axisMapping?.range??{start:b.triggerOutput?.start??0,end:b.triggerOutput?.end??(b.axisMapping?.direction===-1&&axisDefaults(id).domain==='signed'?-100:100)}});
    setTarget(b.target);
    setType(b.type);
    replacement.current=b.id;setMs(b.ms);setCameraDegrees(b.cameraDegrees??90);setWheelSteps(b.wheelSteps??1);
    setChord(b.chord || "");setChordMode(b.chordMode??"unordered");setChordMatch(b.chordMatch??"all");if(b.type==="chord"&&!b.chordMode)setMs(80);
    setParameter(b.conversion?.threshold ?? 50);
    setStick({...structuredClone(b.stickOutput ?? defaults()),});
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
    if (!input || !target || support.level === "blocked") return;
    if(scalar(input)&&!rows.some(b=>b.id===(replacement.current||active?.id))&&rows.length>=3){ws.setNotice('每个单轴最多设置三个范围，请修改已有范围');return;}
    if(directional){
      ws.edit(d=>{const cfg=structuredClone(direction);cfg.enabled=true;cfg.sectors[directionSector].target=target;(d.stickDirections??={})[input]=cfg});
      setDirection(v=>{const n=structuredClone(v);n.enabled=true;n.sectors[directionSector].target=target;return n});
      return;
    }
    const id = replacement.current || active?.id || crypto.randomUUID();
    replacement.current=id;
    ws.edit((d) => {
      if(d.regionDrafts?.[input])d.regionDrafts[input]=d.regionDrafts[input].filter(b=>b.id!==id);
      const a = (d.buttons[input] ??= []);
      if(!a.length&&(scalar(input)||inputKind(input)==='stick')&&!d.controlResponses?.[input]){
        (d.controlResponses??={})[input]=scalar(input)?{inner:0,outer:100,points:[{x:0,y:0},{x:1,y:1}]}:structuredClone(stick);
      }
      const b: Behavior = {
        id,
        type: inputKind(input) === "digital" ? type : "press",
        target,
        ...(inputKind(input)==='stick'?{region}:{}),
        ...(scalar(input)?{axisMapping:{...axisMapping,whole:axisMapping.domain==='signed'&&(targetInfo(target,ws.draft.output)?.kind==='stick'||targetInfo(target,ws.draft.output)?.kind==='axis'||target==='mouse:move')?axisMapping.whole!==false:false}}:{}),
        ms,
        ...(target.startsWith("mouse:wheel")?{wheelSteps}:{}),
        ...(["mouse:angle","mouse:center"].includes(target)?{cameraDegrees}:{}),
        ...(inputKind(input)==="stick"
          ? { stickOutput: {...structuredClone(stick),} }
          : {}),
        ...(type === "chord" ? { chord,chordMode,chordMatch } : {}),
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
  }

  async function captureInput(){if("preview" in ws&&!['running','preview'].includes(ws.session.state))await ws.preview();setCapture("input")}
  function removeRelation(r:Relation){
    if(!r.b.target){ws.edit(d=>{if(d.regionDrafts?.[r.input])d.regionDrafts[r.input]=d.regionDrafts[r.input].filter(b=>b.id!==r.b.id)});if(replacement.current===r.b.id){replacement.current=null;setAddingRegion(false);setComposerOpen(false)}return;}
    if(r.input===input&&r.b.target===target){setTarget('');replacement.current=null;}
    if(r.b.ringSector!==undefined){ws.edit(d=>{const sector=d.stickRings?.[r.input]?.sectors.find(s=>s.id===r.b.ringSector);if(sector)sector.target=''});
    }else if(r.b.directionSector!==undefined){
      const cfg=structuredClone(ws.draft.stickDirections![r.input]);
      const sector=cfg.sectors.find(s=>s.id===r.b.directionSector);if(sector)sector.target='';
      ws.edit(d=>{d.stickDirections![r.input]=cfg});
      if(r.input===input)setDirection(cfg);
    }else ws.edit(d=>{d.buttons[r.input]=d.buttons[r.input].filter(b=>b.id!==r.b.id)});
    ws.setNotice('已删除这一条映射；其他关系保持不变');
  }
  function replaceRelation(r:Relation,side:'input'|'output',value:string){
    const nextInput=side==='input'?value:r.input,nextTarget=side==='output'?value:r.b.target;
    if(!r.b.target&&side==='output'){const b={...r.b,target:value};if(mappingSupport(r.input,value,ws.draft.output,ws.draft.device).level==='blocked'){ws.setNotice('此输入与输出不兼容，请选择其他控件');return;}ws.edit(d=>{d.regionDrafts![r.input]=d.regionDrafts![r.input].filter(x=>x.id!==b.id);(d.buttons[r.input]??=[]).push(b)});editBehavior(r.input,b);return;}
    const nextSupport=mappingSupport(nextInput,nextTarget,ws.draft.output,ws.draft.device);
    if(nextSupport.level==='blocked'){ws.setNotice('此输入与输出不兼容，请选择其他控件');return;}
    if(r.b.directionSector!==undefined&&side==='output'&&nextSupport.level!=='direction'){
      const b={...r.b,id:crypto.randomUUID(),target:nextTarget,directionSector:undefined};
      ws.edit(d=>{const sector=d.stickDirections?.[r.input]?.sectors.find(s=>s.id===r.b.directionSector);if(sector)sector.target='';(d.buttons[nextInput]??=[]).push(b)});
      editBehavior(nextInput,b);return;
    }
    if(!r.b.region&&r.b.ringSector===undefined&&r.b.directionSector===undefined&&nextSupport.level==='direction'){
      const cfg=structuredClone(ws.draft.stickDirections?.[nextInput]??directionDefaults('four'));
      const index=cfg.sectors.findIndex(s=>!s.target);
      if(index<0){ws.setNotice('方向区域已全部映射，请选择需要修改的区域');return;}
      cfg.enabled=true;cfg.sectors[index].target=nextTarget;
      ws.edit(d=>{d.buttons[r.input]=(d.buttons[r.input]??[]).filter(b=>b.id!==r.b.id);(d.stickDirections??={})[nextInput]=cfg});
      editBehavior(nextInput,{id:`direction-${nextInput}-${cfg.sectors[index].id}`,type:'press',ms:0,target:nextTarget,directionSector:cfg.sectors[index].id});setDirection(cfg);setDirectionSector(index);return;
    }
    if(r.b.ringSector!==undefined||r.b.directionSector!==undefined){
      if(side==='input'){
        if(nextInput===r.input)return;
        if(inputKind(nextInput)==='digital'){
          const b={...r.b,id:crypto.randomUUID(),directionSector:undefined,ringSector:undefined};
          ws.edit(d=>{const cfg=r.b.ringSector!==undefined?d.stickRings?.[r.input]:d.stickDirections?.[r.input];const sector=cfg?.sectors.find(s=>s.id===(r.b.ringSector??r.b.directionSector));if(sector)sector.target='';(d.buttons[nextInput]??=[]).push(b)});
          editBehavior(nextInput,b);return;
        }
        const ring=r.b.ringSector!==undefined;
        const collection=ring?ws.draft.stickRings:ws.draft.stickDirections;
        const source=collection?.[r.input],destination=collection?.[nextInput],sid=r.b.ringSector??r.b.directionSector;
        if(inputKind(nextInput)!=='stick'||!source){ws.setNotice('区域映射需要摇杆输入');return;}
        if(destination?.enabled&&JSON.stringify(destination.sectors.map(s=>[s.id,s.center,s.width]))!==JSON.stringify(source.sectors.map(s=>[s.id,s.center,s.width]))){ws.setNotice('所选摇杆已有不同的分区，请先在映射设置中调整');return;}
        if(destination?.sectors.find(s=>s.id===sid)?.target){ws.setNotice('所选摇杆的同一分区已有映射，请先选择空分区');return;}
        const cfg=structuredClone(destination??{...source,sectors:source.sectors.map(s=>({...s,target:''}))});cfg.enabled=true;
        cfg.sectors.find(s=>s.id===sid)!.target=nextTarget;
        ws.edit(d=>{if(ring)(d.stickRings??={})[nextInput]=cfg as StickRing;else(d.stickDirections??={})[nextInput]=cfg as DirectionMap;const from=ring?d.stickRings?.[r.input]:d.stickDirections?.[r.input];const sector=from?.sectors.find(s=>s.id===sid);if(sector)sector.target=''});
        editBehavior(nextInput,{...r.b,id:`${ring?'ring':'direction'}-${nextInput}-${sid}`});if(!ring)setDirection(cfg as DirectionMap);return;
      }
      ws.edit(d=>{const cfg=r.b.ringSector!==undefined?d.stickRings?.[r.input]:d.stickDirections?.[r.input];const sector=cfg?.sectors.find(s=>s.id===(r.b.ringSector??r.b.directionSector));if(sector)sector.target=value});
    }else ws.edit(d=>{d.buttons[r.input]=(d.buttons[r.input]??[]).filter(b=>b.id!==r.b.id);(d.buttons[nextInput]??=[]).push({...r.b,target:nextTarget})});
    editBehavior(nextInput,{...r.b,target:nextTarget});
  }
  const regionNames:Record<string,string>=Object.fromEntries([...Object.entries(ws.draft.stickDirections??{}).map(([id,c])=>['direction:'+id,c.mode==='four'?'四方向区域':c.mode==='eight'?'八方向区域':'四键重叠区域']),...Object.entries(ws.draft.stickRings??{}).map(([id,c])=>['ring:'+id,c.sectors.length===1?'整个外环':'外环分区'])]);
  const navigator=(side:'input'|'output')=><RelationNavigator activeId={active?.id} device={ws.draft.device} key={side+':'+(side==='input'?target:input)} {...{side,input,target,output:ws.draft.output,relations:allRelations,regionNames}} requestPick={false} onSelect={id=>side==='input'?selectInput(id,true):selectTarget(id,true)} onEdit={r=>editBehavior(r.input,r.b)} onRemove={removeRelation} onReplace={(r,v)=>replaceRelation(r,side,v)}/>;
  const [composerOpen,setComposerOpen]=useState(false);
  const introduced=useRef(false);
  const ready=!!input&&!!target;
  const editable=ready||addingRegion;
  useEffect(()=>{if(ready&&directional)setComposerOpen(true)},[input,target,directional]);
  useEffect(()=>{if(ready&&!introduced.current){introduced.current=true;setComposerOpen(true)}if(!input)setComposerOpen(false)},[ready]);
  const settingsKey=JSON.stringify([input,target,type,ms,chord,chordMode,chordMatch,parameter,cameraDegrees,wheelSteps,stick,trigger,direction,directionSector,axisMapping,region]);
  useEffect(()=>{if(ready&&!ringOpen&&support.level!=='blocked')assign()},[settingsKey]);
  useEffect(()=>{if(addingRegion&&input&&replacement.current){const id=replacement.current;ws.edit(d=>{const b=d.regionDrafts?.[input]?.find(b=>b.id===id);if(b){if(scalar(input))b.axisMapping=structuredClone(axisMapping);else b.region={...region}}})}},[settingsKey,addingRegion]);
  const selectionSummary=false;
  const analogStickTarget=(v:string)=>/^pad:(left|right)-stick(?:-[xy])?$/.test(v);
  const analogSettings=analogStickTarget(target)?stick:(ws.draft.buttons[input]?.find(b=>analogStickTarget(b.target))?.stickOutput??defaults());
  const ringValue=ws.draft.stickRings?.[input]??{...ringDefaults(),inner:directional?Math.min(99,direction.outer??80):Math.min(99,analogSettings.outer),sectors:directional?partitionRing(direction.sectors.map(s=>({...s,target:''}))):ringDefaults().sectors};
  function changeRing(r:StickRing){ws.edit(d=>{(d.stickRings??={})[input]=r})}
  function changeStick(s:StickSettings){setStick(s)}
  function addRegion(){
    if(scalar(input)&&rows.length>=3){ws.setNotice('每个单轴最多设置三个范围，请修改已有范围');return;}
    const id=crypto.randomUUID(),r={inner:0,outer:100,center:0,width:360},axis={...axisDefaults(input),whole:false};
    replacement.current=id;setTarget('');setRegion(r);setAxisMapping(axis);setAddingRegion(true);setRingOpen(false);setComposerOpen(true);zoom('input');
    ws.edit(d=>{(d.regionDrafts??={});(d.regionDrafts[input]??=[]).push({id,type:'press',target:'',ms:0,...(scalar(input)?{axisMapping:axis}:{region:r,stickOutput:structuredClone(stick)})})});
  }
  function selectRegion(id:string){const b=rows.find(b=>b.id===id);if(b){editBehavior(input,b)}}
  const regionTabs=<div className="region-tabs">{rows.filter(b=>b.region||b.axisMapping).map((b,i)=><button key={b.id} aria-pressed={replacement.current===b.id} onClick={()=>selectRegion(b.id)}>范围 {i+1}</button>)}<button disabled={scalar(input)&&rows.length>=3} onClick={()=>{addRegion()}}>＋ 新范围</button></div>;
  const controlDeadzone=ws.draft.controlResponses?.[input]??(scalar(input)?{inner:axisMapping.deadzone?.inner??0,outer:100-(axisMapping.deadzone?.outer??0),points:[{x:0,y:0},{x:1,y:1}]}:stick);
  const deadzoneFields=<ControlDeadzoneFields value={controlDeadzone} onChange={value=>{ws.edit(d=>{(d.controlResponses??={})[input]={...structuredClone(controlDeadzone),...value}});if(inputKind(input)==='stick')setStick(v=>({...v,...value}))}}/>;
  const relationEditor=<details className="mapping-composer" data-compact={inputKind(input)==='digital'} open={composerOpen&&editable} onClick={e=>e.stopPropagation()}>
    <summary aria-disabled={!editable} onClick={e=>{e.preventDefault();if(editable)setComposerOpen(!composerOpen)}}>映射设置 <span>{input ? inputName(input) : "待选输入"} → {target ? labelTarget(target,ws.draft.output) : "待选输出"}</span></summary>
    <div className="composer-scroll">
      {inputKind(input)==='stick'&&!directional&&!ringOpen&&<section><h3>生效区域</h3>
      <div className="region-editor-body"><MappingRegionVisual limits={reachableLimits(mappingInputControls(devices.find(d=>d.id===ws.draft.device)!).find(c=>c.id===input)??resolvePair(input,devices.find(d=>d.id===ws.draft.device)?.controls??[])??undefined)} value={region} deadzone={ws.draft.controlResponses?.[input]??stick} onChange={setRegion} others={rows.filter(b=>b.id!==replacement.current&&b.region).map(b=>({id:b.id,label:labelTarget(b.target,ws.draft.output),value:b.region!}))} onSelect={selectRegion}/><div className="region-editor-fields">{regionTabs}<Choice label="区域" value={region.inner===0&&region.outer===100&&region.width===360?'整个摇杆':region.width===360?'外环':'方向区域'} options={['整个摇杆','外环','方向区域']} onChange={v=>setRegion(v==='整个摇杆'?{inner:0,outer:100,center:0,width:360}:v==='外环'?{inner:80,outer:100,center:0,width:360}:{inner:0,outer:100,center:0,width:90})}/><div className="region-number-pair"><NumberField slider={false} label="区域起点" value={region.inner} min={0} max={region.outer-1} unit="%" onChange={inner=>setRegion({...region,inner})}/><NumberField slider={false} label="区域终点" value={region.outer} min={region.inner+1} max={100} unit="%" onChange={outer=>setRegion({...region,outer})}/>
      </div>{region.width<360&&<div className="region-number-pair"><NumberField slider={false} label="中心方向" value={region.center} min={0} max={360} unit="°" onChange={center=>setRegion({...region,center})}/><NumberField slider={false} label="方向宽度" value={region.width} min={1} max={360} unit="°" onChange={width=>setRegion({...region,width})}/></div>}
      {deadzoneFields}</div></div><p className="hint">区域使用死区处理后的输入。重叠区域同时生效，不会修改其他映射。</p></section>}


      {inputKind(input)==='stick'&&ws.draft.stickRings?.[input]?.enabled&&<details className="stick-ring-section" open={ringOpen} onToggle={e=>setRingOpen(e.currentTarget.open)}><summary>外环区域 · 额外映射{ws.draft.stickRings?.[input]?.enabled?' · 已启用':''}</summary><StickRingEditor key={input} value={ringValue} device={ws.draft.device} input={input} output={ws.draft.output} onChange={changeRing}/></details>}

              <div className="behavior-context">
                <h3>{active ? "编辑已有关系" : "映射设置"}</h3>
                <p>
                  {input ? inputName(input) : "未选择输入"} →{" "}
                  {labelTarget(target, ws.draft.output)}
                </p>
                {directional&&<StickDirections value={direction} output={ws.draft.output} target={target} selected={directionSector} onSelect={i=>{setDirectionSector(i);setTarget(direction.sectors[i]?.target??'');replacement.current=null}} onChange={v=>{setDirection(v);setTarget(v.sectors[directionSector]?.target??'');ws.edit(d=>{(d.stickDirections??={})[input]=structuredClone(v)})}}/>}
                {target.startsWith("mouse:wheel")&&<NumberField label="每次滚动格数" value={wheelSteps} min={1} max={100} step={1} onChange={v=>setWheelSteps(Math.max(1,Math.min(100,Math.round(v))))}/>}
                {input&&inputKind(input)==='digital'&&<ButtonBehaviorSettings
                  type={type} onType={kind=>{
                    const existing=rows.find(b=>b.target===target&&b.type===kind);
                    if(existing)editBehavior(input,existing);
                    else{setType(kind);setMs(200);if(kind==='chord'){setChord('');setChordMode('held');setChordMatch('all')}}
                  }} exclusive={!!ws.draft.exclusive[input]} onExclusive={v=>ws.edit(d=>{d.exclusive[input]=v})}
                  ms={ms} onMs={setMs} chord={chord} onChord={setChord} chordMode={chordMode} onChordMode={setChordMode} chordMatch={chordMatch} onChordMatch={setChordMatch} members={chordMembers}/>}
                {scalar(input)&&<section className="axis-range-editor">
 <div className="region-editor-body">
 <AxisRegionVisual start={axisMapping.whole?-100:(axisMapping.range?.start??0)} end={axisMapping.whole?100:(axisMapping.range?.end??100)} unipolar={axisMapping.domain==='unipolar'} deadzone={ws.draft.controlResponses?.[input]??{inner:axisMapping.deadzone?.inner??0,outer:100-(axisMapping.deadzone?.outer??0)}} onChange={(start,end)=>setAxisMapping({...axisMapping,whole:false,range:{start,end}})} others={rows.filter(b=>b.id!==replacement.current&&b.axisMapping?.range).map(b=>({id:b.id,label:labelTarget(b.target,ws.draft.output),value:b.axisMapping!.range!}))} onSelect={selectRegion}/>
 <div className="region-editor-fields">{regionTabs}<AxisMappingSettings value={{...axisMapping,whole:axisMapping.domain==='signed'&&(targetInfo(target,ws.draft.output)?.kind==='stick'||target==='mouse:move')?axisMapping.whole!==false:false}} onChange={setAxisMapping} digital={targetInfo(target,ws.draft.output)?.kind==='digital'} stick={targetInfo(target,ws.draft.output)?.kind==='stick'} oneWayOutput={targetInfo(target,ws.draft.output)?.kind==='trigger'} motion={target==='mouse:move'}/>{deadzoneFields}</div></div>
 {['axis','stick','trigger'].includes(targetInfo(target,ws.draft.output)?.kind??'')||target==='mouse:move'?<StickEditor curveOnly value={{inner:0,outer:100,points:axisMapping.curve??[{x:0,y:0},{x:1,y:1}]}} onChange={v=>setAxisMapping({...axisMapping,curve:v.points})}/>:null}
 {active&&<button onClick={()=>removeRelation({input,b:active})}>删除这个范围</button>}
 </section>}
                <FieldGroup>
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
                {inputKind(input)==="stick" &&
                  support.level !== "blocked" && !directional &&
                  (['axis','stick','trigger'].includes(targetInfo(target,ws.draft.output)?.kind??'')||['mouse:move','mouse:flick','mouse:snap'].includes(target)) && (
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
                      <StickEditor curveOnly
                        value={{...stick,flickTuning:{snap:80,sweep:70,releaseSpeed:2.5,inner:50,outer:90,...stick.flickTuning,snapOnly:target==="mouse:snap"}}}
                        onChange={changeStick}
                        flick={["mouse:flick","mouse:snap"].includes(target)}
                      />
                    </div>
                  )}

                {["mouse:angle","mouse:center"].includes(target)&&<section><h3>{target==='mouse:angle'?'旋转角度':'视角回中'}</h3><Calibration360 ws={ws}/>{target==='mouse:angle'?<NumberField label="水平旋转角度" value={cameraDegrees} min={-3600} max={3600} unit="°" onChange={setCameraDegrees}/>:<p className="hint">快速回中：向上 100° 后向下 45°，按共用 360° count 换算。</p>}</section>}
                {target&&<p
                  className={
                    "hint " + (support.level === "blocked" ? "warning" : "")
                  }
                >
                  {support.text}
                </p>}

              </div>
    </div>

  </details>;
  return (
    <>
      <div className="mapping-heading">
        <div>
        </div>
        <Segments
          label="面板聚焦"
          value={focus}
          onChange={(v) => zoom(v, true)}
          items={[
            { value: "input", label: "输入优先" },
            { value: "output", label: "输出优先" },
          ]}
        />
      </div>
      <div
        className={"bidirectional focus-workspace " + (narrow ? "stacked" : "")}
        data-selection-summary={selectionSummary}
        data-editing={editable&&composerOpen}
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
          defaultLayout={{ input: 70, output: 30 }}
        >
          <ResizablePanel
            id="input"
            style={{
              overflow: "visible",
              maxHeight: "none",
              touchAction: "pan-y",
            }}
            minSize={narrow ? "160px" : "300px"}
          >
            <InputSnapshotScope device={ws.draft.device}><MappingPane
              moving={moving}
              editing={editable&&composerOpen}
              action={!selectionSummary&&inputCollapsed ? <Button onClick={captureInput}>识别实体输入</Button> : undefined}
              side="input"
              collapsed={inputCollapsed||selectionSummary}
              focused={focus === "input"}
              onFocus={() => {if(!selectionSummary)zoom("input")}}
              summary={navigator("input")}
            >
              <CardHeading title="实体输入" value={ws.selectedDevice?devices.find(d=>d.id===ws.draft.device)?.name??"未知设备":"离线编辑"}/>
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
            minSize={narrow ? "160px" : "300px"}
          >
            <MappingPane
              moving={moving}
              editing={editable&&composerOpen}
              action={!selectionSummary&&outputCollapsed ? <Button onClick={() => setCapture("target")}>录入映射目标</Button> : undefined}

              side="output"
              collapsed={outputCollapsed||selectionSummary}
              focused={focus === "output"}
              onFocus={() => {if(!selectionSummary)zoom("output")}}
              summary={navigator("output")}
            >
              <CardHeading title="输出配置" value={outputTitle}/>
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

      <section className="shared-mapping-composer" aria-label="映射设置">{relationEditor}</section>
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
