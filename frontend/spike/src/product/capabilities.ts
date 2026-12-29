import {pairMembers} from './controlLayouts';
import {realBackend} from './runtimeMode';
import {supportsImu,supportsTouch} from "./AimSettings";
import {devices,names,mappingInputControls,type Draft } from "./model";
// Presentation descriptors for supported personas. The production compiler and
// native target preflight remain authoritative; export-persona-targets tests
// every control here against that path.
export type Target = {
  id: string;
  label: string;
  kind: "digital" | "stick" | "axis" | "trigger" | "motion" | "impulse";
  x?: number;
  y?: number;
};
export const outputNames = [
  "Xbox 360",
  "Xbox One",
  "Switch Pro",
  "DualSense Edge",
  "DualShock 4",
  "Switch 2",
  "仅键鼠",
];
const face = ["south", "east", "west", "north"];
export function padTargets(output: string): Target[] {
  if (output === "仅键鼠") return [];
  const sony = output.startsWith("Dual"),
    sw = output === "Switch Pro" || output === "Switch 2",
    labels = sony
      ? ["×", "○", "□", "△"]
      : sw
        ? ["B", "A", "Y", "X"]
        : ["A", "B", "X", "Y"],
    coords = [
      [465, 222],
      [503, 184],
      [427, 184],
      [465, 146],
    ];
  return [
    ...(output==='Switch 2'?[{id:'pad:system',label:'Home',x:300,y:320},{id:'pad:capture',label:'截图',x:255,y:368},{id:'pad:c',label:'C',x:345,y:368},{id:'pad:back-left',label:'GL',x:90,y:480},{id:'pad:back-right',label:'GR',x:510,y:480}].map(t=>({...t,kind:'digital' as const})):[]),
    ...(sony?[{id:'pad:system',label:'PS',kind:'digital' as const,x:300,y:320}]:[]),
    ...(output==='DualSense Edge'?[{id:'fn-left',label:'左 Fn',x:205,y:480},{id:'fn-right',label:'右 Fn',x:395,y:480},{id:'mute',label:'静音',x:300,y:368}].map(t=>({...t,id:'pad:'+t.id,kind:'digital' as const})):[]),
    ...[{id:"ls",label:sony?"L3":"LS",x:205,y:420},{id:"rs",label:sony?"R3":"RS",x:395,y:420},...(output === "DualSense Edge" ? [{id:"back-left",label:"左背键",x:90,y:480},{id:"back-right",label:"右背键",x:510,y:480}] : [])].map(t=>({...t,id:"pad:"+t.id,kind:"digital" as const})),
    ...face.map((id, i) => ({
      id: "pad:" + id,
      label: labels[i],
      kind: "digital" as const,
      x: coords[i][0],
      y: coords[i][1],
    })),
    ...["up", "down", "left", "right"].map((id, i) => ({
      id: "pad:" + id,
      label: ["↑", "↓", "←", "→"][i],
      kind: "digital" as const,
      x: [160, 160, 125, 195][i] + (sony ? 0 : 80),
      y: [150, 220, 185, 185][i] + (sony ? 0 : 90),
    })),
    {
      id: "pad:lb",
      label: sony ? "L1" : sw ? "L" : "LB",
      kind: "digital",
      x: 150,
      y: 85,
    },
    {
      id: "pad:rb",
      label: sony ? "R1" : sw ? "R" : "RB",
      kind: "digital",
      x: 480,
      y: 85,
    },
    {
      id: "pad:lt",
      label: sony ? "L2" : sw ? "ZL" : "LT",
      kind: sw ? "digital" : "trigger",
      x: 150,
      y: 40,
    },
    {
      id: "pad:rt",
      label: sony ? "R2" : sw ? "ZR" : "RT",
      kind: sw ? "digital" : "trigger",
      x: 480,
      y: 40,
    },
    {
      id: "pad:left-stick",
      label: "左摇杆 XY",
      kind: "stick",
      x: sony ? 240 : 160,
      y: sony ? 285 : 185,
    },
    {
      id: "pad:right-stick",
      label: "右摇杆 XY",
      kind: "stick",
      x: 385,
      y: 285,
    },
    {
      id: "pad:menu",
      label: sony ? "Options" : sw ? "+" : "Menu",
      kind: "digital",
      x: 355,
      y: 190,
    },
    {
      id: "pad:view",
      label: sony ? "Share" : sw ? "−" : "View",
      kind: "digital",
      x: 275,
      y: 190,
    },
    ...(sony
      ? [
          {
            id: "pad:touch",
            label: "触摸点击",
            kind: "digital" as const,
            x: 315,
            y: 128,
          },
        ]
      : []),
  ];
}
export const keys = [
  "Escape",
  "1",
  "2",
  "3",
  "4",
  "5",
  "6",
  "7",
  "8",
  "9",
  "0",
  "Backspace",
  "Tab",
  "Q",
  "W",
  "E",
  "R",
  "T",
  "Y",
  "U",
  "I",
  "O",
  "P",
  "Enter",
  "Shift",
  "A",
  "S",
  "D",
  "F",
  "G",
  "H",
  "J",
  "K",
  "L",
  "Control",
  "Z",
  "X",
  "C",
  "V",
  "B",
  "N",
  "M",
  "Alt",
  "Space",
  "ArrowLeft",
  "ArrowUp",
  "ArrowDown",
  "ArrowRight",
];
export const mouseTargets: Target[] = [
  { id: "mouse:left", label: "左键", kind: "digital" },
  { id: "mouse:right", label: "右键", kind: "digital" },
  { id: "mouse:middle", label: "中键", kind: "digital" },
  { id: "mouse:x1", label: "侧键 1", kind: "digital" },
  { id: "mouse:x2", label: "侧键 2", kind: "digital" },
  { id: "mouse:wheel-up", label: "滚轮向上", kind: "impulse" },
  { id: "mouse:wheel-down", label: "滚轮向下", kind: "impulse" },
  { id: "mouse:move", label: "连续移动 XY", kind: "motion" },
];
export const cameraTargets:Target[]=[{id:"mouse:flick",label:"FlickStick",kind:"motion"},{id:"mouse:snap",label:"Flick",kind:"motion"},{id:"mouse:angle",label:"旋转角度",kind:"impulse"},{id:"mouse:center",label:"视角回中",kind:"impulse"}];
export function mappingPadTargets(output:string):Target[]{
 return padTargets(output).flatMap(t=>t.kind==='stick'?[t,...['x','y'].map(axis=>({id:t.id+'-'+axis,label:t.label.replace('XY',axis.toUpperCase()),kind:'axis' as const}))]:[t]);
}
export function targetInfo(id: string, output: string): Target | undefined {
  const camera=cameraTargets.find(t=>t.id===id);if(camera)return camera;
  if(id === "mouse:snap")return {id,label:"单 Flick",kind:"motion"};
  if (id === "mouse:flick") return { id, label: "Flick 转向", kind: "motion" };
  if (id.startsWith("key:"))
    return { id, label: id.slice(4).replaceAll("+", " + "), kind: "digital" };
  return [...mappingPadTargets(output), ...mouseTargets].find((t) => t.id === id);
}
export function labelTarget(id: string, output: string) {
  if(id === "imu:virtual")return "虚拟 IMU";
  return targetInfo(id, output)?.label ?? "待指定目标";
}
export function inputKind(input: string,device?:string) {
  if(input.startsWith("Bipolar:")&&pairMembers(input))return "axis";
  if(pairMembers(input))return "stick";
  if(/^(LS|RS)[XY]$/.test(input))return 'axis';
  const dev=devices.find(d=>d.id===device);
  const declared=dev?mappingInputControls(dev).find(c=>c.id===input):undefined;
  if(declared)return declared.kind;
  return (["LS", "RS"].includes(input) || input.startsWith("HidAxis"))
    ? "stick"
    : ["L2", "R2"].includes(input)
      ? "trigger"
      : "digital";
}
export function mappingSupport(input: string, target: string, output: string,device?:string) {
  if(realBackend&&target.startsWith('key:')&&target.includes('+'))return {level:'blocked',text:'组合键输出尚未接入正式配置适配器；可用多条普通目标映射。'};
  const from = inputKind(input,device),
    to = targetInfo(target, output)?.kind;
  if(from==='axis'||from==='trigger')return (to==='stick'||to==='axis'||to==='trigger'||to==='digital'||target==='mouse:move')?{level:'direct',text:'按轴值映射；每个生效范围可分别选择输出。'}:{level:'blocked',text:'请选择单轴、扳机、按键或鼠标移动目标。'};
  if(from==='stick'&&to==='axis')return {level:'direct',text:`双轴 → 单轴：取输入的 ${target.endsWith('-y')?'Y':'X'} 分量，保留双轴死区与曲线处理；另一输出轴不受此映射影响。`};
  if(['mouse:angle','mouse:center'].includes(target))return from==='digital'?{level:'direct',text:'按触发方式执行一次视角动作，使用共用 360° count。'}:from==='trigger'?{level:'parameter',text:'扳机越过阈值时执行一次视角动作。'}:{level:'blocked',text:'旋转角度与视角回中需要选择按键或扳机输入。'};
  if (!to) return { level: "blocked", text: "请选择当前目标支持的输出。" };
  if (from === "digital" && to === "digital")
    return { level: "direct", text: "数字 → 数字，可直接建立映射。" };
  if (from === to)
    return { level: "direct", text: "同类模拟量；专业参数可在下方编辑。" };
  if (from === "trigger" && to === "digital")
    return {
      level: "parameter",
      text: "有损：行程转为数字按压，请确认触发阈值。",
    };
  if (from === "stick" && to === "digital") return {level:"direction",text:"选择四向或八向的区域，将当前按键映射到该方向。"};
    if (from === "stick" && to === "motion")
    return {
      level: "parameter",
      text: "速度型输出，请指定移动速度；不等于按钮。",
    };
  if (from === "digital" && to === "impulse")
    return { level: "direct", text: "离散滚轮事件，无保持状态。" };
  return {
    level: "blocked",
    text: "此输入/输出组合尚未纳入原型契约，不能建立。",
  };
}
export type ConversionRow = {
  id: string;
  before: string;
  label?: string;
  after: string;
  level: string;
  reason: string;
  to?: string;
};
export function conversionRows(
  d: Draft,
  next: string,
  principle: string,
): ConversionRow[] {
  const rows: ConversionRow[] = [];
  for (const [input, bindings] of Object.entries(d.buttons))
    for (const b of bindings) {
      if (!b.target.startsWith("pad:")) {
        rows.push({
          id: b.id,
          before: labelTarget(b.target, d.output),
          after: labelTarget(b.target, next),
          level: "完全兼容",
          reason: "键鼠目标不依赖虚拟设备",
          to: b.target,
        });
        continue;
      }
      const old = targetInfo(b.target, d.output),
        dest = targetInfo(b.target, next);
      let to = dest?.id,
        level = "完全兼容",
        reason = "相同控件语义";
      if (face.some((x) => "pad:" + x === b.target)) {
        if (principle === "功能语义") {
          to = undefined;
          level = "必须手动选择";
          reason = "确认/取消等游戏语义未知，不能由标签推断";
        } else if (principle === "按键标签" && old) {
          to = padTargets(next).find((t) => t.label === old.label)?.id;
          level = to ? "等效转换" : "必须手动选择";
          reason = to
            ? "保留相同标签，位置可能改变"
            : "新设备没有同名面键，请选位置原则或手动处理";
        } else {
          level = "等效转换";
          reason = "按南/东/西/北物理位置对应，Switch标签会变化";
        }
      }
      if (!dest && principle !== "按键标签") {
        to = undefined;
        level = "无法支持";
        reason = "新目标没有这个控件，必须先解决";
      }
      if (inputKind(input,d.device) === "trigger" && dest?.kind === "digital" && old?.kind !== "digital") {
        level = "有损转换";
        reason = "模拟行程不能保留；按选定阈值转换为按下／松开";
      }
      rows.push({
        id: b.id,
        label: names[input]??input,
        before: (names[input]??input) + " → " + (old?.label ?? labelTarget(b.target,d.output)),
        after: to ? labelTarget(to, next) : "待解决",
        level,
        reason,
        to,
      });
    }
  for (const m of ["simple", "quaternion"] as const) {
    if(d.gyroEnabled===false || d.gyro.postureMode || d.gyro.module!==m)continue;
    const t = d.routes[m];
    if ((t.startsWith("pad:") && !targetInfo(t, next)) || (t === "imu:virtual" && !supportsImu(next)))
      rows.push({
        id: "route:" + m,
        label: "陀螺仪输出",
        before: (d.aim[m].imuMode==='直接穿透'?'陀螺仪穿透':m==='simple'?'简单陀螺仪':'四元数陀螺仪') + " → " + labelTarget(t, d.output),
        after: "待解决",
        level: "无法支持",
        reason: "空间瞄准目标在新设备中不可用",
      });
  }
  for (const [gesture, t] of Object.entries(d.touchRegions===undefined?d.routes.touch:{}))
    if (t.startsWith("pad:") && !targetInfo(t, next))
      rows.push({
        id: "touch:" + gesture,
        before: gesture + " → " + labelTarget(t, d.output),
        after: "待解决",
        level: "无法支持",
        reason: "触摸输出目标在新设备中不可用，需明确选择替代输出",
      });
  for(const r of d.touchRegions??[])for(const a of r.actions)if(a.target.startsWith('pad:')&&!targetInfo(a.target,next))rows.push({id:'touch-action:'+a.id,before:r.name+' → '+labelTarget(a.target,d.output),after:'待解决',level:'无法支持',reason:'区域行为目标在新设备中不可用',to:undefined});
  if(d.touchPassthrough&&!supportsTouch(next))rows.push({id:'touch-passthrough',label:'触摸板穿透',before:'触摸板穿透',after:'待处理',level:'无法支持',reason:'新输出没有触摸板，可移除此副本中的穿透设置'});
  return rows;
}
export function conversionChoices(
  d: Draft,
  row: ConversionRow,
  next: string,
): Target[] {
  const targets = [
    ...mappingPadTargets(next),
    ...mouseTargets,
    ...keys.map((k) => ({
      id: "key:" + k,
      label: k,
      kind: "digital" as const,
    })),
  ];
  if(row.id.startsWith('touch-action:')) {
    const action=d.touchRegions?.flatMap(r=>r.actions).find(a=>a.id===row.id.slice(13));
    return targets.filter(t=>t.kind===(action?.mode==='stick'?'stick':'digital'));
  }
  if (row.id.startsWith("route:"))
    return targets.filter((t) => t.kind === "stick" || t.id === "mouse:move");
  if (row.id.startsWith("touch:"))
    return targets.filter((t) =>
      row.id === "touch:单指移动"
        ? t.kind === "motion"
        : t.kind === "digital" || t.kind === "impulse",
    );
  const source = Object.entries(d.buttons).find(([, rows]) =>
    rows.some((b) => b.id === row.id),
  )?.[0];
  // Manual resolution offers only direct mappings; lossy threshold decisions stay explicit.
  return source
    ? targets.filter(
        (t) => mappingSupport(source, t.id, next,d.device).level === "direct",
      )
    : [];
}
