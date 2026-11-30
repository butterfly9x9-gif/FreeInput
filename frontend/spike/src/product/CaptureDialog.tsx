import {controlSlot} from './deviceAssets';
import {realBackend} from './runtimeMode';
import {subscribeInput,getInputSnapshot} from './InputMonitor';
import { useEffect, useRef, useState } from "react";
import { Button } from "@/components/ui/button";
import {
  Dialog,
  DialogContent,
  DialogHeader,
  DialogTitle,
  DialogDescription,
  DialogFooter,
} from "@/components/ui/dialog";
import { padTargets } from "./capabilities";
import { keyboardLayout } from "./KeyboardArt";
import { devices,names,inputControls } from "./model";
export function CaptureDialog({
  kind,
  device,
  output = "Xbox One",
  singleKeyOnly = false,
  onClose,
  onConfirm,
}: {
  kind: string;
  device?:string;
  output?: string;
  singleKeyOnly?: boolean;
  onClose: () => void;
  onConfirm: (v: string) => void;
}) {
  const [result, setResult] = useState(""),
    [seconds, setSeconds] = useState(10),
    [expired, setExpired] = useState(false),
    [padStatus, setPadStatus] =
      useState("手柄监听：等待浏览器公开标准布局设备");
  const area = useRef<HTMLDivElement>(null);
  useEffect(() => {
    area.current?.focus();
    const until = performance.now() + 10000;
    const id = setInterval(() => {
      const left = Math.max(0, Math.ceil((until - performance.now()) / 1000));
      setSeconds(left);
      if (!left) {
        setExpired(true);
        clearInterval(id);
      }
    }, 100);
    return () => clearInterval(id);
  }, []);
  useEffect(() => {
    if(realBackend){
 if(!['input','target'].includes(kind)||expired)return;
 const choose=(id:string)=>{if(kind==='input'){setResult(id);return;}const slot=controlSlot(id),alias:Record<string,string>={L3:'ls',R3:'rs',PS:'system',Guide:'system',Mute:'mute',FnL:'fn-left',FnR:'fn-right',BackL:'back-left',BackR:'back-right',Home:'system',Capture:'view'};const target='pad:'+(alias[slot]??slot);if(padTargets(output).some(t=>t.id===target))setResult(target);};
 setPadStatus('读取当前来源：请先在工作台启动输入监看或映射会话');
 let previous=getInputSnapshot(),candidate='',since=0;
 return subscribeInput(()=>{const now=getInputSnapshot();if(!now||now.origin!=='backend'||(device&&now.device!==device)||!document.hasFocus()){previous=now;return;}
 const edge=Object.keys(now.pressCounts??{}).find(x=>previous?.pressCounts&&(now.pressCounts![x]>(previous.pressCounts[x]??0)))??now.buttons.find(x=>previous&&!previous.buttons.includes(x));if(edge)choose(edge);
 const axis=Object.entries(now.sticks).find(([,xy])=>Math.hypot(...xy)>.55)?.[0]??(now.triggers[0]>.55?'L2':now.triggers[1]>.55?'R2':'');
 if(axis!==candidate){candidate=axis;since=performance.now();}else if(axis&&performance.now()-since>=80)choose(axis);
 previous=now;setPadStatus('当前真实来源 · 轴需持续越过55%达80ms');});
 }
 if (!["target", "input"].includes(kind) || expired) return;
    let frame = 0;
    const previous = new Map<string, boolean[]>();
    const ids = [
      "south",
      "east",
      "west",
      "north",
      "lb",
      "rb",
      "lt",
      "rt",
      "view",
      "menu",
      "",
      "",
      "up",
      "down",
      "left",
      "right",
    ];
    const allowed = new Set(padTargets(output).map((t) => t.id));
    function poll() {
      const pads = Array.from(navigator.getGamepads?.() ?? []).filter(
        (p): p is Gamepad => !!p && p.connected && p.mapping === "standard",
      );
      setPadStatus(
        pads.length
          ? `标准手柄监听中 · ${pads.length} 个设备`
          : "未发现标准布局手柄；可用下方模拟事件检查原型流程",
      );
      const live = new Set<string>();
      for (const p of pads) {
        const id = p.index + ":" + p.id;
        live.add(id);
        const now = [
          ...p.buttons.map((b) => b.pressed || b.value > 0.55),
          Math.hypot(p.axes[0] ?? 0, p.axes[1] ?? 0) > 0.55,
          Math.hypot(p.axes[2] ?? 0, p.axes[3] ?? 0) > 0.55,
        ];
        const old = previous.get(id);
        if (old)
          now.forEach((down, i) => {
            const target =
              "pad:" +
              (i === p.buttons.length
                ? "left-stick"
                : i === p.buttons.length + 1
                  ? "right-stick"
                  : (ids[i] ?? ""));
            if (down && !old[i]) {
              if (kind === "input") {
                const physical: Record<string, string> = {
                  south: "Cross",
                  east: "Circle",
                  west: "Square",
                  north: "Triangle",
                  lb: "L1",
                  rb: "R1",
                  lt: "L2",
                  rt: "R2",
                  up: "Up",
                  down: "Down",
                  left: "Left",
                  right: "Right",
                  "left-stick": "LS",
                  "right-stick": "RS",
                };
                const id = physical[target.slice(4)];
                if (id) setResult(id);
              } else if (allowed.has(target)) setResult(target);
            }
          });
        previous.set(id, now);
      }
      for (const key of previous.keys())
        if (!live.has(key)) previous.delete(key);
      frame = requestAnimationFrame(poll);
    }
    frame = requestAnimationFrame(poll);
    return () => cancelAnimationFrame(frame);
  }, [kind, output, expired, device]);
  function key(e: React.KeyboardEvent) {
    if (e.key === "Escape") return;
    if (!["keyboard", "target"].includes(kind) || expired || e.repeat) return;
    if (e.key === "Tab" || e.metaKey || e.key === "F4" || e.key === "F10") {
      setResult("");
      return;
    }
    e.preventDefault();
    e.stopPropagation();
    const k =
      e.code.startsWith("Numpad") || e.code === "Backslash"
        ? e.code
        : e.code === "Space"
          ? "Space"
          : e.key.length === 1
            ? e.key.toUpperCase()
            : e.key;
    if (
      (!singleKeyOnly && ["Control", "Alt", "Shift"].includes(k)) ||
      !keyboardLayout.some((key) => key.id === k)
    )
      return;
    setResult(
      "key:" +
        (singleKeyOnly ? [] : ["Control", "Alt", "Shift"])
          .filter((_, i) => [e.ctrlKey, e.altKey, e.shiftKey][i])
          .concat(k)
          .join("+"),
    );
  }
  return (
    <Dialog
      open
      onOpenChange={(v) => {
        if (!v) onClose();
      }}
    >
      <DialogContent>
        <DialogHeader>
          <DialogTitle>
            {realBackend ? (kind === 'input' ? '操作当前手柄以选择输入。' : '在下方操作键盘或鼠标，或操作当前监看的手柄。Tab 切换焦点，Escape 取消。') : kind === "input"
              ? "识别实体输入"
              : kind === "target"
                ? "录入映射目标"
                : kind === "keyboard"
                  ? "录入键盘目标"
                  : "录入鼠标目标"}
          </DialogTitle>
          <DialogDescription>
            {kind === "input"
              ? "监听浏览器公开的标准手柄，未接HID或设备实例关联；也可使用明确标注的模拟事件检查流程。"
              : "在下方区域操作键盘或鼠标；标准手柄通过浏览器Gamepad API监听。没有HID或全局Hook；Tab切换焦点，Escape取消。"}
          </DialogDescription>
        </DialogHeader>
        <div
          ref={area}
          tabIndex={0}
          className="capture-area"
          onKeyDown={key}
          onContextMenu={(e) => e.preventDefault()}
          onPointerDown={(e) => {
            if (["mouse", "target"].includes(kind) && !expired) {
              e.preventDefault();
              setResult(
                [
                  "mouse:left",
                  "mouse:middle",
                  "mouse:right",
                  "mouse:x1",
                  "mouse:x2",
                ][e.button] || "",
              );
            }
          }}
          onWheel={(e) => {
            if (["mouse", "target"].includes(kind) && !expired)
              setResult(e.deltaY < 0 ? "mouse:wheel-up" : "mouse:wheel-down");
          }}
        >
          <strong>
            {expired ? "已超时，未修改映射" : result || "在此区域操作"}
          </strong>
          <p>
            {expired ? "关闭后可重新识别" : `剩余 ${seconds} 秒 · 结果需确认`}
          </p>
        </div>
        {kind === "target" && (
          <div className="capture-target-status">
            <p aria-live="polite">{padStatus}</p>
            {!realBackend&&<details>
              <summary>模拟手柄事件（不代表实体识别）</summary>
              <div className="toolbar">
                {padTargets(output)
                  .filter((t) =>
                    ["pad:south", "pad:left-stick", "pad:rt"].includes(t.id),
                  )
                  .map((t) => (
                    <Button
                      key={t.id}
                      disabled={expired}
                      variant="outline"
                      onClick={() => setResult(t.id)}
                    >
                      模拟目标 {t.label}
                    </Button>
                  ))}
              </div>
              {!padTargets(output).length && (
                <p>当前仅键鼠目标，没有虚拟手柄能力。</p>
              )}
            </details>}
          </div>
        )}
        {kind === "input" && (
          <p className="hint" aria-live="polite">
            {padStatus}
          </p>
        )}
        {kind === "input" && !realBackend && (
          <div className="toolbar">
            <Button
              variant="outline"
              disabled={expired}
              onClick={() => setResult("Cross")}
            >
              模拟 Cross 按下
            </Button>
            <Button
              variant="outline"
              disabled={expired}
              onClick={() => setResult("LS")}
            >
              模拟摇杆越过 35%
            </Button>
            <Button
              variant="outline"
              disabled={expired}
              onClick={() => setResult("R2")}
            >
              模拟扳机越过 35%
            </Button>
            <Button
              variant="ghost"
              disabled={expired}
              onClick={() => setResult("")}
            >
              模拟 2% 漂移（忽略）
            </Button>
            <p className="hint">
              轴阈值35%仅为识别原型；真实接入需中心基线、迟滞与持续证据，不更改映射死区。
            </p>
          </div>
        )}
        <p aria-live="polite">
          候选：{kind === "input" ? (inputControls(devices.find(d=>d.id===device)!).find(c=>c.id===result)?.label??names[result]??result) || "无" : result || "无"}
        </p>
        <DialogFooter>
          <Button variant="outline" onClick={onClose}>
            取消识别
          </Button>
          <Button
            disabled={!result || expired}
            onClick={() => {
              onConfirm(result);
              onClose();
            }}
          >
            确认选择
          </Button>
        </DialogFooter>
      </DialogContent>
    </Dialog>
  );
}
