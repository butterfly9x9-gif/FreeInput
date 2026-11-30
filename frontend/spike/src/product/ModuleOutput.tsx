import {realBackend} from './runtimeMode';
import {devices} from "./model";
import {supportsTouch} from "./AimSettings";
import { useState } from "react";
import { Button } from "@/components/ui/button";
import { Switch } from "@/components/ui/switch";
import { Choice, Section } from "./controls";
import { OutputPicker } from "./OutputPicker";
import { labelTarget, targetInfo } from "./capabilities";
import type { Workspace } from "./state";
export function ModuleOutput({
  ws,
  module,
}: {
  ws: Workspace;
  module: "simple" | "quaternion";
}) {
  const [target, setTarget] = useState(ws.draft.routes[module]);
  const kind = targetInfo(target, ws.draft.output)?.kind,
    valid = kind === "motion" || kind === "stick";
  return (
    <Section
      eyebrow="输出映射"
      title={module === "simple" ? "Simple 输出" : "Quaternion 输出"}
      description="此模块编辑共享配置的独立输出，不改变其他运动模块。"
    >
      <OutputPicker
        output={ws.draft.output}
        value={target}
        onSelect={setTarget}
      />
      <p className="hint">
        瞄准输出仅选连续鼠标移动或虚拟摇杆；Aim-Matched 生产反求不在本原型执行。
      </p>
      <Button
        disabled={!valid}
        onClick={() => {
          ws.edit((d) => {
            d.routes[module] = target;
          });
          ws.setNotice("已更新此空间模块的示例输出");
        }}
      >
        保存此模块映射
      </Button>
      <p>已配置：{labelTarget(ws.draft.routes[module], ws.draft.output)}</p>
    </Section>
  );
}
export {TouchEditor} from "./TouchEditor";
