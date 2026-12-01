import {InputConversionDialog} from './InputConversionDialog';
import {inputConversionRows} from './inputConversion';
import {outputName} from "./outputName";
import {realBackend} from './runtimeMode';
import {InputMonitor} from "./InputMonitor";
import {
  ArrowUpRight,
  Gamepad2,
  Move3d,
  Touchpad,
  ArrowRight,
  Layers,
} from "lucide-react";
import { useState } from "react";
import { Badge } from "@/components/ui/badge";
import { Field, FieldLabel, FieldGroup } from "@/components/ui/field";
import { Choice } from "./controls";
import { DeviceVisual } from "./DeviceVisual";
import { ProfileUI } from "./ProfileUI";
import { ConversionDialog } from "./ConversionDialog";
import { devices } from "./model";
import { labelTarget, outputNames } from "./capabilities";
import type { Workspace } from "./state";
export function Home({
  ws,
  navigate,
}: {
  ws: Workspace;
  navigate: (p: string) => void;
}) {
  const [next, setNext] = useState("");
  const [nextInput,setNextInput]=useState("");
  const device = devices.find((d) => d.id === ws.selectedDevice);
  return (
    <>
      <header className="workspace-title">
        <div>
          <h1>工作台</h1>
        </div>
        <Badge variant="outline">{realBackend?"v0.1":"v0.1 · 交互原型"}</Badge>
      </header>
      {"session" in ws&&<p className="hint" role="status" aria-live="polite">会话状态：{!ws.selectedDevice?'尚未连接手柄':({idle:'未启动',starting:'正在启动',waiting:'初始化完成，等待有效输入',running:'真实映射运行中',preview:'仅输入监看',exited:'已停止，请查看诊断或重新连接输入'} as Record<string,string>)[ws.session.state]??ws.session.state}</p>}
      {"retryMonitor" in ws&&<Button variant="outline" disabled={!ws.selectedDevice||ws.busy||['starting','running'].includes(ws.session.state)} onClick={ws.retryMonitor}>重新连接输入</Button>}
      <div className="workbench-studio">
        <section className="device-stage">
          <div className="row">
            <span className="eyebrow">CONTROLLER / 当前来源</span>
            <Badge variant="outline">
              {!ws.available
                ? "服务不可用"
                : device
                  ? (realBackend?"真实来源 · 已选择":"示例设备 · 已选择")
                  : "未选择设备"}
            </Badge>
          </div>
          {device ? (
            <div className="hero-art">
              <DeviceVisual
                device={device.id}
                compact
                mapped={Object.keys(ws.draft.buttons)}
                onSelect={(id) => navigate(id === "Gyro" ? "gyro" : id === "Touch" || id.startsWith("HidTouch") ? "touch" : "mapping")}
                showMotion
              />
            </div>
          ) : (
            <div className="hero-art empty-note">
              <Gamepad2 />
              <h2>{ws.online.length ? "选择要映射的手柄" : "尚未连接手柄"}</h2>
              <p>仍可新建、选择和编辑 Profile。</p>
            </div>
          )}
          <div className="device-stage-caption">
            <div>
              <p className="eyebrow">
                {device?.sub || "OFFLINE / 配置仍可编辑"}
              </p>
              <h2>{device?.name || "等待选择来源"}</h2>
            </div>
            <div className="source-route"><span>映射至</span><ArrowRight/><strong>{outputName(ws.draft.output)}</strong></div>
          </div>
          <InputMonitor device={device}/>{"preview" in ws&&<div className="toolbar"><button onClick={ws.preview}>开始真实输入监看</button><label><input type="checkbox" checked={ws.feedback} onChange={e=>ws.setFeedback(e.target.checked)}/> 会话震动反馈</label></div>}
        </section>
        <section className="workspace-card">
          <header>
            <span className="eyebrow">WORKSPACE / 配置总览</span>
            <h2>开始编辑</h2>
            <p className="hint">设备、输出与 Profile，在这里一起选择。</p>
          </header>
          <FieldGroup>
            <Field>
              <FieldLabel htmlFor="device-select">实体控制器</FieldLabel>
              <select
                id="device-select"
                value={ws.selectedDevice || ""}
                onChange={(e) => {const key=e.target.value;if(key!==ws.selectedDevice)setNextInput(key)}}
              >
                <option value="" disabled>
                  {ws.online.length ? "请选择在线设备" : "没有在线设备"}
                </option>
                {devices
                  .filter((d) => ws.online.includes(d.id))
                  .map((d) => (
                    <option key={d.id} value={d.id}>
                      {d.name} · {d.sub}
                    </option>
                  ))}
              </select>
            </Field>
            {device&&device.controls?.length!==0&&inputConversionRows(ws.draft,device).length>0&&<div role="alert" className="notice">当前设备缺少配置中的部分输入。<button onClick={()=>setNextInput(device.id)}>处理不兼容输入</button></div>}
            <div className="device-capabilities" aria-label="设备能力（示例）">{[["普通输入",!!device],["陀螺仪",!!device?.gyro],["触摸板",!!device?.touch]].map(([label,ok])=><span key={String(label)} className={ok?"supported":""}>{ok?"✓":"—"} {label}</span>)}<small>{realBackend?"App 协议声明能力":"示例能力"}</small></div>
            <Choice
              label="虚拟输出目标"
              value={outputName(ws.draft.output)}
              options={outputNames.map(outputName)}
              onChange={(v) => {
                const output=outputNames.find(id=>outputName(id)===v)??v;if (output !== ws.draft.output) setNext(output);
              }}
              help={ws.draft.output==='Switch 2'?'Switch 2 Pro 完整协议需要支持它的接收软件（如 Steam Input）完成连接；普通手柄测试网页可能无法收到输入。':'切换前预览兼容差异，原配置保留。'}
            />
            <Field>
              <FieldLabel htmlFor="profile-select">Profile</FieldLabel>
              <select
                id="profile-select"
                value="current"
                onChange={(e) => ws.selectProfile(e.target.value)}
              >
                <option value="current">{ws.draft.name} · 当前草稿</option>
                {ws.library.map((p) => (
                  <option key={p.id} value={p.id}>
                    {p.draft.name}
                  </option>
                ))}
              </select>
            </Field>
          </FieldGroup>
          {!realBackend&&<details className="asset-demo-picker"><summary>原型设备素材预览 · 九种型号与布局兜底</summary>
            <label htmlFor="asset-demo-device">示例设备（不读取真实手柄）</label>
            <select id="asset-demo-device" value={ws.selectedDevice || ""} onChange={e=>ws.simulateDevices([e.target.value])}>
              <option value="" disabled>选择示例</option>
              {devices.map(d=><option key={d.id} value={d.id}>{d.name}</option>)}
            </select>
            <p className="hint">仅切换原型来源；真实名称与布局代表图分别保留，现有映射草稿不删除。</p>
          </details>}
          <ProfileUI ws={ws} compact />
          <div className="workspace-save-state">
            <Layers />
            <span>
              {ws.dirty ? "草稿有未保存更改" : "配置已就绪"}
              <small>
                {ws.applied ? "已应用此版本" : "session" in ws && ["running","preview","starting"].includes(ws.session.state) ? `会话${ws.session.state==="running"?"运行中":ws.session.state==="preview"?"监看中":"启动中"} · 当前草稿未应用` : "未启动真实映射会话"}
              </small>
            </span>
          </div>
      <div className="workspace-modules">
        {[
          {
            id: "mapping",
            icon: Gamepad2,
            title: "基础映射",
            desc: "按键 · 摇杆 · 扳机",
            available: !!device,
            count: (()=>{const n=Object.values(ws.draft.buttons).flat().length+Object.values(ws.draft.stickDirections??{}).filter(v=>v.enabled).flatMap(v=>v.sectors.filter(s=>s.target)).length+Object.values(ws.draft.stickRings??{}).filter(v=>v.enabled).flatMap(v=>v.sectors.filter(s=>s.target)).length;return n?`${n} 条关系`:"未映射"})(),
          },
          {
            id: "gyro",
            icon: Move3d,
            title: "空间瞄准",
            desc: "Simple · Quaternion",
            available: !!device?.gyro,
            count: ws.draft.gyroEnabled ? `${ws.draft.gyro.module==='simple'?'Simple':ws.draft.gyro.quaternion.algorithm} · ${labelTarget(ws.draft.routes[ws.draft.gyro.module],ws.draft.output)}` : ws.draft.gyroConfigured ? "关闭" : "未映射",
          },
          {
            id: "touch",
            icon: Touchpad,
            title: "触摸板",
            desc: "区域 · 手势 · 触摸 · 按下",
            available: !!device?.touch,
            count: ws.draft.touchPassthrough ? "穿透" : ws.draft.touch ? "区域" : ws.draft.touchConfigured ? "关闭" : "未映射",
          },
        ].map(({ id, icon: Icon, title, desc, count, available }) => (
          <button key={id} disabled={!available} onClick={() => navigate(id)}>
            <Icon />
            <div>
              <h3>{title}</h3>
              <p>{desc}</p>
            </div>
            <span>{available?count:"没有"}</span>
            <ArrowUpRight />
          </button>
        ))}
      </div>
        </section>
      </div>
      <details className="help-inline">
        <summary>第一次使用？查看简短帮助</summary>
        <p>
          {realBackend?"选择设备与配置，保存并编译后点击应用并启动。真实输入监看不会创建输出；停止会话会释放输出并恢复设备可见性。":"选择设备与配置，进入对应输入页面点选输出。保存保留草稿；模拟应用只演示确认过程，不会创建虚拟设备。"}
        </p>
      </details>

      {nextInput&&<InputConversionDialog ws={ws} next={nextInput} onClose={()=>setNextInput("")}/>}
      {next && (
        <ConversionDialog ws={ws} next={next} onClose={() => setNext("")} />
      )}
    </>
  );
}
import {Button} from '@/components/ui/button';
