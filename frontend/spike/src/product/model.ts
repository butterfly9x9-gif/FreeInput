import {gyroOutputIssue} from './gyroAvailability';
import {layoutControls,pairMembers,migrateLegacyInputDraft} from './controlLayouts';
import type {InputControl} from './inputPresentation';
import {validatePosture,type PostureSettings} from './postureModel';
import {repairLegacyConversions} from './legacyConversion';
import {validateStickRings,ringOverlap,partitionRing,type StickRing} from './stickRingModel';
import {validFlickTuning,type FlickTuning} from './flickTuning';
import {overlaps} from './touchGeometry';
import {validateTouchRegions} from './touchValidation';
export type TouchRegion = {id:string;name:string;rect:[number,number,number,number];actions:{id:string;mode:string;target:string;gain:number;radius:number;minimumSpeed:number;swipeDistance:number;outside?:"hold"|"continue"|"stop";directions?:Record<string,string>;mouseMode?:"counts"|"turns";mouseSpan?:"horizontal"|"vertical";mouseAmount?:number;originZone?:number;originShape?:"circle"|"region"|"any";speedPercent?:number;flickTuning?:FlickTuning;shape?:"circle"|"region";geometry?:"fixed_edge"|"floating_radius"|"floating_edge";centerSize?:number;flickMode?:"speed"|"stick"}[]};
import {defaultFilterTuning,validFilterTuning,migrateFilterTuning,type FilterTuningState} from './filterModel';
import {defaultAim,type AimSettings} from "./AimSettings";
import {validGameCalibration} from './gameCalibrationModel';
export type StickSettings = { flickTuning?:FlickTuning; inner: number; outer: number; points: Point[] };
export type TriggerSettings = {
  start: number;
  end: number;
  hysteresis: number;
};
export type Behavior = {region?:{inner:number;outer:number;center:number;width:number};axisMapping?:import("./AxisMappingSettings").AxisMapping;wheelSteps?:number;cameraDegrees?:number;
  ringSector?:number;
  directionSector?:number;
  id: string;
  type: "press" | "hold" | "double" | "tap" | "release" | "chord";
  target: string;
  ms: number;
  chord?: string;
  chordMode?: "held" | "unordered" | "ordered";
  chordMatch?: "any" | "all";
  conversion?: { kind: string; threshold: number };
  stickOutput?: StickSettings;
  triggerOutput?: TriggerSettings;
};
export type Point = { x: number; y: number; bend?:number; smooth?:boolean };
export type DirectionMap={enabled:boolean;mode:'four'|'eight'|'overlap';threshold:number;outer?:number;sectors:{id:number;center:number;width:number;target:string}[]};
export type Draft = {regionDrafts?:Record<string,Behavior[]>;controlResponses?:Record<string,StickSettings>;gyroConfigured?:boolean;touchConfigured?:boolean;
 stickDirections?:Record<string,DirectionMap>;
 stickRings?:Record<string,StickRing>;
  gyroEnabled?:boolean;
  posture?:PostureSettings;
  gyroClutch?:{mode:"none"|"hold_off"|"hold_on"|"toggle";input:string;unipolar:boolean;direction:number;press:number;release:number};
  filterTuning: FilterTuningState;
  counts360: number;
  aim: {simple:AimSettings;quaternion:AimSettings};
  touchPassthrough: boolean;
  touchRegions?: TouchRegion[];
  touchAllowOverlap?: boolean;
  name: string;
  output: string;
  device: string;
  buttons: Record<string, Behavior[]>;
  exclusive: Record<string, boolean>;
  stick: { inner: number; outer: number; points: Point[]; flick: boolean };
  gyro: {
    module: "simple" | "quaternion";
    postureMode?:boolean;
    simple: { sensitivity: number };
    quaternion: { algorithm: string; sensitivity: number };
    filter: string;
    peakW: boolean;
  };
  touch: boolean;
  routes: { simple: string; quaternion: string; touch: Record<string, string> };
};
export type DeviceDefinition = {id:string;name:string;sub:string;layout:string;family?:string;visualModel?:string;accel?:boolean;gyro:boolean;touch:boolean;back:boolean;clutchControls?:{id:string;label:string;kind:string;unipolar:boolean}[];controls?:import('./inputPresentation').InputControl[]};
export const devices: DeviceDefinition[] = [
  {id:"hid-lab",name:"通用 HID · 双触摸板示例",sub:"12 按键 · 3 轴控件 · 2 触摸板",layout:"generic",gyro:false,touch:true,back:false},
  {
    id: "dse",
    visualModel: "dualsense-edge",
    name: "DualSense Edge",
    sub: "USB · 对称摇杆",
    layout: "sony",
    gyro: true,
    touch: true,
    back: true,
  },
  {
    id: "xbox",
    visualModel: "xbox-one",
    name: "Xbox Controller",
    sub: "XInput · 非对称摇杆",
    layout: "xbox",
    gyro: false,
    touch: false,
    back: false,
  },
  {
    id: "generic",
    name: "Generic HID",
    sub: "通用布局 · 能力待确认",
    layout: "generic",
    gyro: false,
    touch: false,
    back: false,
  },
  {"id": "ds4", "name": "DualShock 4", "visualModel": "dualshock-4", "layout": "sony", "family": "sony", "sub": "原型示例 · 非真实设备识别", "gyro": true, "touch": true, "back": false},
  {"id": "dualsense", "name": "DualSense", "visualModel": "dualsense", "layout": "sony", "family": "sony", "sub": "原型示例 · 非真实设备识别", "gyro": true, "touch": true, "back": false},
  {"id": "series", "name": "Xbox Series", "visualModel": "xbox-series", "layout": "xbox", "family": "xbox", "sub": "原型示例 · 非真实设备识别", "gyro": false, "touch": false, "back": false},
  {"id": "elite", "name": "Xbox Elite Series 2", "visualModel": "xbox-elite-2", "layout": "xbox", "family": "xbox", "sub": "原型示例 · 非真实设备识别", "gyro": false, "touch": false, "back": false},
  {"id": "switch", "name": "Switch Pro", "visualModel": "switch-pro", "layout": "switch", "family": "switch", "sub": "原型示例 · 非真实设备识别", "gyro": true, "touch": false, "back": false},
  {"id": "joycon", "name": "Joy-Con pair", "visualModel": "joy-con", "layout": "switch", "family": "switch", "sub": "原型示例 · 非真实设备识别", "gyro": true, "touch": false, "back": false},
  {"id": "joycon2", "name": "Joy-Con 2 pair", "visualModel": "joy-con-2", "layout": "switch", "family": "switch", "sub": "原型示例 · 非真实设备识别", "gyro": true, "touch": false, "back": false},
  {"id": "third-xbox", "name": "第三方手柄 · 非对称布局", "visualModel": "", "layout": "xbox", "family": "xbox", "sub": "原型示例 · 非真实设备识别", "gyro": false, "touch": false, "back": false},
  {"id": "third-sony", "name": "第三方手柄 · 对称布局", "visualModel": "", "layout": "sony", "family": "sony", "sub": "原型示例 · 非真实设备识别", "gyro": true, "touch": true, "back": false},
  {"id": "third-switch", "name": "第三方手柄 · Switch布局", "visualModel": "", "layout": "switch", "family": "switch", "sub": "原型示例 · 非真实设备识别", "gyro": true, "touch": false, "back": false},
];
export const initial: Draft = {
  filterTuning:defaultFilterTuning(),counts360:0,aim:{simple:defaultAim(),quaternion:defaultAim()},touchPassthrough:false,
  name: "Precision / 精准瞄准",
  device: "dse",
  output: "Xbox One",
  exclusive: { Cross: true },
  buttons: {
    Cross: [
      { id: "cross-regular", type: "press", target: "pad:south", ms: 200 },
      { id: "cross-hold", type: "hold", target: "pad:east", ms: 200 },
    ],
    Square: [
      { id: "square-press", type: "press", target: "pad:west", ms: 200 },
    ],
  },
  stick: {
    inner: 8,
    outer: 98,
    points: [
      { x: 0, y: 0 },
      { x: 1, y: 1 },
    ],
    flick: false,
  },
  gyro: {
    module: "quaternion",
    simple: { sensitivity: 1 },
    quaternion: { algorithm: "AxisSpace", sensitivity: 1.5 },
    filter: "Raw",
    peakW: false,
  },
  touch: false,
  routes: {
    simple: "mouse:move",
    quaternion: "pad:right-stick",
    touch: { 左侧轻点: "key:Space", 右侧轻点: "mouse:right" },
  },
};
export const names: Record<string, string> = {
  LSX:'左摇杆 X',LSY:'左摇杆 Y',RSX:'右摇杆 X',RSY:'右摇杆 Y',
  ...Object.fromEntries(Array.from({length:12},(_,i)=>[`HidButton${i+1}`,`按键 ${i+1}`])),
  HidAxis1:"轴控件 1", HidAxis2:"轴控件 2", HidAxis3:"轴控件 3",
  L3:"左摇杆按压",R3:"右摇杆按压",PS:"系统键",Mute:"静音键",FnL:"左 Fn",FnR:"右 Fn",
  Cross: "× / 南侧按键",
  Circle: "○ / 东侧按键",
  Square: "□ / 西侧按键",
  Triangle: "△ / 北侧按键",
  LS: "左摇杆",
  RS: "右摇杆",
  L2: "左扳机",
  R2: "右扳机",
  L1: "左肩键",
  R1: "右肩键",
  Touch: "触摸板",
  Menu: "菜单键",
  View: "查看 / 分享键",
  BackL: "左背键",
  BackR: "右背键",
  Up: "十字键 ↑",
  Down: "十字键 ↓",
  Left: "十字键 ←",
  Right: "十字键 →",
};
export const behaviorNames = {
  press: "普通按压",
  hold: "长按",
  double: "双击",
  tap: "短按（兼容）",
  release: "释放触发",
  chord: "组合按压",
};
export function validate(d: Draft) {
  const e: string[] = [...validateTouchRegions(d),...validateStickRings(d.stickRings),...validatePosture(d.posture,d.output)];
  if(d.gyro.postureMode!==undefined&&typeof d.gyro.postureMode!=="boolean")e.push("姿态模式状态无效");
  if(d.gyroEnabled&&d.gyro.postureMode&&!d.posture)e.push("姿态配置缺失，请重新选择姿态模式");
  if(d.gyroEnabled&&!d.gyro.postureMode){
    const issue=gyroOutputIssue(d.gyro.module,d.routes[d.gyro.module],d.aim[d.gyro.module].imuMode==='直接穿透');
    if(issue)e.push(issue);
  }
  for(const [id,v] of Object.entries(d.stickDirections??{}))if((!['LS','RS'].includes(id)&&!pairMembers(id))||!v||!['four','eight','overlap'].includes(v.mode)||!Number.isFinite(v.threshold)||v.threshold<=0||v.threshold>100||(v.outer!==undefined&&(!Number.isFinite(v.outer)||v.outer<=v.threshold||v.outer>100))||!Array.isArray(v.sectors)||v.sectors.length>8||v.sectors.some(s=>!Number.isFinite(s.center+s.width)||s.width<=0||s.width>360||typeof s.target!=='string'))e.push('摇杆方向区域无效');
  for(const v of Object.values(d.controlResponses??{}))if(!v||!Number.isFinite(v.inner+v.outer)||v.inner<0||v.outer>100||v.inner>=v.outer||!Array.isArray(v.points)||v.points.length<2||v.points.length>64||v.points[0].x!==0||v.points.at(-1)?.x!==1||v.points.some((p,i)=>!Number.isFinite(p.x+p.y)||p.x<0||p.x>1||p.y<0||p.y>1||(i>0&&(p.x<=v.points[i-1].x||p.y<v.points[i-1].y))))e.push('控件死区或曲线无效');
  for(const b of Object.values(d.buttons).flat())if(b.axisMapping){const a=b.axisMapping;if(a.deadzone&&(!Number.isFinite(a.deadzone.inner+a.deadzone.outer)||a.deadzone.inner<0||a.deadzone.outer<0||a.deadzone.inner+a.deadzone.outer>=100))e.push('轴死区无效');if(a.range&&(!Number.isFinite(a.range.start+a.range.end)||a.range.start===a.range.end||Math.min(a.range.start,a.range.end)<(a.domain==='unipolar'?0:-100)||Math.max(a.range.start,a.range.end)>100))e.push('轴范围无效');if(!['signed','unipolar'].includes(a.domain)||![1,-1].includes(a.direction)||!['x','y'].includes(a.component)||![a.threshold,a.release,a.speed].every(Number.isFinite)||a.threshold<=0||a.threshold>100||a.release<=0||a.release>a.threshold||a.speed<=0||a.speed>100000)e.push('轴映射参数无效');}
  for(const b of Object.values(d.buttons).flat())if(b.target.startsWith('mouse:wheel')&&b.wheelSteps!==undefined&&(!Number.isInteger(b.wheelSteps)||b.wheelSteps<1||b.wheelSteps>100))e.push('滚轮次数需要是 1–100 的整数');
  for(const b of Object.values(d.buttons).flat())if(['mouse:angle','mouse:center'].includes(b.target)){
   if(!Number.isFinite(d.counts360)||d.counts360<=0||d.counts360>10000000)e.push('视角动作需要有效的共用 360° count');
   if(b.cameraDegrees!==undefined&&(!Number.isFinite(b.cameraDegrees)||Math.abs(b.cameraDegrees)>3600))e.push('旋转角度须在 −3600° 至 3600° 之间');
  }
  const clutch=d.gyroClutch;
  if(clutch&&(!['none','hold_off','hold_on','toggle'].includes(clutch.mode)||typeof clutch.input!=='string'||typeof clutch.unipolar!=='boolean'||![1,-1].includes(clutch.direction)||!Number.isFinite(clutch.press)||!Number.isFinite(clutch.release)||clutch.release<0||clutch.press>1||clutch.release>=clutch.press))e.push('陀螺仪启停参数无效');
  if(d.gyroEnabled&&clutch&&clutch.mode!=='none'&&!clutch.input)e.push('请选择启停按键或轴');
  if(!validFilterTuning(d.filterTuning))e.push('滤波参数无效');
  if(!Number.isFinite(d.counts360)||d.counts360<0||d.counts360>10000000)e.push('360° Counts 无效');
  if(typeof d.touchPassthrough!=='boolean')e.push('触摸穿透配置无效');
  for(const a of Object.values(d.aim??{})){
    if(a.useGameCalibration&&!validGameCalibration(a.gameCalibration))e.push('游戏校准结果无效，请重新导入');
    if(a?.accelSmooth!==undefined&&(typeof a.accelSmooth!=='boolean'||a.accelSmooth&&!a.accelPoint))e.push('加速曲线平滑节点无效');
    if(a?.accelBoundarySmooth!==undefined&&typeof a.accelBoundarySmooth!=='boolean')e.push('加速曲线平滑连接无效');
    if(a?.accelBends&&(!a.accelPoint||!Array.isArray(a.accelBends)||a.accelBends.length!==2||a.accelBends.some(v=>!Number.isFinite(v)||Math.abs(v)>100)))e.push('加速曲线弯曲程度无效');
    if(a?.accelPoint&&(!Array.isArray(a.accelPoint)||a.accelPoint.length!==2||!a.accelPoint.every(Number.isFinite)||a.accelPoint[0]<=0||a.accelPoint[0]>=1||a.accelPoint[1]<0||a.accelPoint[1]>1))e.push('加速控制点无效');
    if(!a||Object.entries(defaultAim()).some(([k,v])=>typeof v==='number'&&(typeof a[k as keyof AimSettings]!=='number'||!Number.isFinite(a[k as keyof AimSettings])))||Object.values(a).some(v=>typeof v==='number'&&!Number.isFinite(v))||!(a.minSpeed>=0&&a.maxSpeed>a.minSpeed&&a.maxSpeed<=2000)||!(a.inner>=0&&a.outer>a.inner&&a.outer<=100)||!['Circular','Elliptical','Per Axis'].includes(a.shape)||!['Local Yaw','Local Roll','World','Player'].includes(a.gameSpace)||!['匹配游戏空间','直接穿透'].includes(a.imuMode)||!['Off','Linear','Convex','Concave'].includes(a.curve)||a.responseH===0||a.responseV===0||a.accelMin<0||a.accelMax<=a.accelMin||a.accelMax>2000||a.accelGain<1||a.accelGain>16||a.curveStrength<1||a.curveStrength>5||[a.deadH,a.deadV,a.endH,a.endV].some(v=>v<0||v>2000)||[a.gainV].some(v=>v<0||v>16)||(a.endH>0&&a.endH<=a.deadH)||(a.endV>0&&a.endV<=a.deadV)||(a.shape==='Elliptical'&&((a.endH===0)!==(a.endV===0))))e.push('瞄准参数范围或区间关系无效');
  }

  if (!d.name.trim()) e.push("请为配置命名");
  if (
    !(
      d.stick.inner >= 0 &&
      d.stick.inner < d.stick.outer &&
      d.stick.outer <= 100
    )
  )
    e.push("摇杆内死区必须小于外边界");
  d.stick.points.forEach((p, i, a) => {
    if (
      p.x < 0 ||
      p.x > 1 ||
      p.y < 0 ||
      p.y > 1 ||
      (p.smooth!==undefined&&typeof p.smooth!=='boolean') || !Number.isFinite(p.x + p.y) || !Number.isFinite(p.bend??0) || Math.abs(p.bend??0)>100 ||
      (i > 0 && (p.x <= a[i - 1].x || p.y < a[i - 1].y))
    )
      e.push("曲线必须单调，X 严格递增，范围 0–1");
  });
  Object.values(d.buttons)
    .flat()
    .forEach((b) => {
      const s = b.stickOutput;
      if(s?.flickTuning&&!validFlickTuning(s.flickTuning))e.push("FlickStick 参数无效");
      if (
        s &&
        (!(s.inner >= 0 && s.inner < s.outer && s.outer <= 100) ||
          !Array.isArray(s.points) ||
          s.points.length < 2 ||
          s.points.length > 8 ||
          s.points.some(
            (p, i, a) =>
              (p.smooth!==undefined&&typeof p.smooth!=='boolean') || !Number.isFinite(p.x + p.y) || !Number.isFinite(p.bend??0) || Math.abs(p.bend??0)>100 ||
              p.x < 0 ||
              p.x > 1 ||
              p.y < 0 ||
              p.y > 1 ||
              (i > 0 && (p.x <= a[i - 1].x || p.y < a[i - 1].y)),
          ) ||
          s.points[0].x !== 0 ||

          s.points.at(-1)!.x !== 1)
      )
        e.push("映射摇杆参数无效");
      const t = b.triggerOutput;
      if (
        t &&
        (!(t.start >= 0 && t.start < t.end && t.end <= 100) ||
          !(t.hysteresis >= 0 && t.hysteresis <= t.start))
      )
        e.push("映射扳机参数无效");
      if (!Number.isFinite(b.ms) || b.ms < 1 || b.ms > 2000)
        e.push("行为时间应为 1–2000 ms");
    });
  return [...new Set(e)];
}
export function parseDraft(text: string): Draft {
  const o = JSON.parse(text);
  if (!["mapper-ux-demo/1", "mapper-ux-demo/2.1"].includes(o.schema))
    throw Error("只支持原型格式 mapper-ux-demo/1 或 /2.1，不修改正式 Profile");
  const d = o.draft as Draft;
  if (
    !d ||
    typeof d.name !== "string" ||
    typeof d.output !== "string" ||
    typeof d.device !== "string" || !d.device.trim() || d.device.length > 512 ||
    !d.buttons ||
    Array.isArray(d.buttons) ||
    typeof d.exclusive !== "object" ||
    !d.exclusive ||
    !Array.isArray(d.stick?.points) ||
    d.stick.points.length < 2 ||
    d.stick.points.length > 8 ||
    !d.gyro?.simple ||
    !d.gyro?.quaternion
  )
    throw Error("配置结构不完整");
  if (
    !["simple", "quaternion"].includes(d.gyro.module) ||
    !["Gravity-Ray", "AxisSpace", "AxisRay"].includes(
      d.gyro.quaternion.algorithm,
    ) ||
    !["Raw", "Observe", "WDP", "Peak Stop（实验）", "WDP + Peak Stop（实验）"].includes(d.gyro.filter)
  )
    throw Error("未知运动模式");
  if (
    !Number.isFinite(d.gyro.simple.sensitivity) ||
    !Number.isFinite(d.gyro.quaternion.sensitivity) ||
    Object.values(d.exclusive).some((v) => typeof v !== "boolean")
  )
    throw Error("参数类型无效");
  for (const [key, rows] of Object.entries(d.buttons)) {
    if (
      (!/^[A-Za-z0-9_:.-]{1,160}$/.test(key)&&!pairMembers(key)) || ["__proto__","constructor","prototype"].includes(key) ||
      !Array.isArray(rows) ||
      rows.some(
        (b) =>
          !b ||
          typeof b.id !== "string" ||
          !["press", "hold", "double", "tap", "release", "chord"].includes(
            b.type,
          ) ||
          typeof b.target !== "string",
      ) ||
      new Set(rows.map((b) => b.id)).size !== rows.length
    )
      throw Error("按键行为结构无效");
  }
  for(const rows of Object.values(d.buttons))for(const b of rows){
    if(b.chordMode!==undefined&&(b.type!=='chord'||!['held','unordered','ordered'].includes(b.chordMode)||!['any','all'].includes(b.chordMatch??'')||typeof b.chord!=='string'||(b.chordMode!=='held'&&(!Number.isFinite(b.ms)||b.ms<1||b.ms>2000))))throw Error('组合设置无效');
  }
  const points = d.stick.points;
  if (
    points[0].x !== 0 ||

    points.at(-1)!.x !== 1
  )
    throw Error("曲线端点必须为 (0,0) 与 (1,1)");
  for(const rows of Object.values(d.buttons))for(const b of rows)if(b.target==='mouse:flick'&&b.stickOutput?.flickTuning?.snapOnly)b.target='mouse:snap';
  for(const r of Object.values(d.stickRings??{}))if(r.sectors.some((a,i)=>r.sectors.some((b,j)=>j>i&&ringOverlap(a,b))))r.sectors=partitionRing(r.sectors);
  d.filterTuning = migrateFilterTuning(d.filterTuning,d.gyro.filter);
  d.counts360 ??= 0;
  d.aim ??= {simple:defaultAim(),quaternion:defaultAim()};
  if(!d.aim.simple||!d.aim.quaternion)throw Error('瞄准配置不完整');
  d.touchPassthrough ??= false;
  if(d.touchPassthrough)d.touch=false;
  // Preserve deliberately overlapping legacy layouts on import. New drafts
  // remain non-overlapping; never discard existing geometry to migrate policy.
  for(const r of d.touchRegions??[])for(const a of r.actions??[])if(a.mode==='stick'&&a.outside==='continue')a.outside='hold';
  if(d.touchAllowOverlap===undefined&&Array.isArray(d.touchRegions)&&d.touchRegions.every(r=>Array.isArray(r.rect)&&r.rect.length===4))
    d.touchAllowOverlap=d.touchRegions.some((r,i)=>d.touchRegions!.some((b,j)=>j<i&&overlaps(r.rect,b.rect)));
  d.routes ??= structuredClone(initial.routes);
  const aliases: Record<string, string> = {
    A: "pad:south",
    B: "pad:east",
    X: "pad:west",
    Y: "pad:north",
    Space: "key:Space",
  };
  for (const rows of Object.values(d.buttons))
    for (const b of rows) b.target = aliases[b.target] ?? b.target;
  if (
    !d.routes ||
    typeof d.routes.simple !== "string" ||
    typeof d.routes.quaternion !== "string" ||
    !d.routes.touch ||
    Object.values(d.routes.touch).some((v) => typeof v !== "string")
  )
    throw Error("模块输出结构无效");
  repairLegacyConversions(d);
  const errors = validate(d);
  if (errors.length) throw Error(errors.join("；"));
  const device=devices.find(device=>device.id===d.device);
  return device?migrateLegacyInputDraft(d,device):d;
}

// Shared input catalog for the list and diagram; live capabilities take precedence.
export function inputControls(def:DeviceDefinition):InputControl[] {
 if(def.controls)return layoutControls(def,def.controls);
 if(def.layout==='generic')return [...Array.from({length:12},(_,i)=>({id:`HidButton${i+1}`,label:`按键 ${i+1}`,kind:'digital'})),...Array.from({length:3},(_,i)=>({id:`HidAxis${i+1}`,label:`轴控件 ${i+1}`,kind:'stick'})),...Array.from({length:def.touch?2:0},(_,i)=>({id:`HidTouch${i+1}`,label:`触摸板 ${i+1}`,kind:'digital'}))];
 const ids=['Cross','Circle','Square','Triangle','Up','Down','Left','Right','L1','R1','L2','R2','LS','RS','L3','R3','Menu','View'];
 if(def.layout==='sony')ids.push('PS');
 if(def.visualModel==='dualsense-edge'||def.id==='dse')ids.push('Mute','FnL','FnR');
 if(def.back)ids.push('BackL','BackR');
 if(def.touch)ids.push('Touch');
 return ids.map(id=>({id,label:names[id],kind:['LS','RS'].includes(id)?'stick':['L2','R2'].includes(id)?'trigger':'digital'}));
}

// Scalar stick components are list choices, never additional diagram controls.
export function mappingInputControls(def:DeviceDefinition){
 return inputControls(def).flatMap(c=>c.kind==='stick'&&['LS','RS'].includes(c.id)
  ?[c,...['X','Y'].map(axis=>({id:c.id+axis,label:(c.id==='LS'?'左摇杆':'右摇杆')+' '+axis,kind:'axis'}))]:[c]);
}
