import { useState } from "react";
import { Button } from "@/components/ui/button";
import { Badge } from "@/components/ui/badge";
import { Input } from "@/components/ui/input";
import { Alert, AlertTitle, AlertDescription } from "@/components/ui/alert";
import { FieldGroup, Field, FieldLabel } from "@/components/ui/field";
import {
  Dialog,
  DialogContent,
  DialogHeader,
  DialogTitle,
  DialogDescription,
  DialogFooter,
} from "@/components/ui/dialog";
import { Section, NumberField, Choice } from "./controls";
export function DesignSystem() {
  const [amount, setAmount] = useState(25),
    [modal, setModal] = useState(false),
    [output, setOutput] = useState("Mouse");
  return (
    <>
      <div className="home-heading">
        <div>
          <p className="eyebrow">MAPPER / DESIGN LANGUAGE</p>
          <h1>克制的外观，明确的反馈。</h1>
          <p className="muted">
            可操作的组件样本 · 主题共享语义，不共享状态颜色猜测。
          </p>
        </div>
      </div>
      <Section eyebrow="01 / FOUNDATION" title="颜色、排版与节奏">
        <div className="swatches">
          {[
            "background",
            "card",
            "primary",
            "muted",
            "foreground",
            "destructive",
          ].map((s) => (
            <div key={s}>
              <i style={{ background: `var(--${s})` }} />
              <span>{s}</span>
            </div>
          ))}
        </div>
        <div className="type-spec">
          <h1>把复杂功能，变成自然操作。</h1>
          <h2>模块标题 / 24</h2>
          <p>正文 / 14–16 · 中文优先系统字体，不依赖远程字体。</p>
          <small>辅助说明 / 12 · 空间采用 4 / 8 / 12 / 16 / 24 / 32。</small>
        </div>
      </Section>
      <div className="two-column">
        <Section eyebrow="02 / CONTROLS" title="参数与交互">
          <FieldGroup>
            <Field>
              <FieldLabel htmlFor="ds-input">配置名称</FieldLabel>
              <Input id="ds-input" defaultValue="Precision" />
            </Field>
            <NumberField
              label="示例参数"
              value={amount}
              onChange={setAmount}
              unit="%"
            />
            <Choice
              label="输出方式"
              value={output}
              options={["Mouse", "Joystick", "Aim-Matched"]}
              onChange={setOutput}
            />
          </FieldGroup>
          <div className="toolbar">
            <Button onClick={() => setModal(true)}>打开确认弹窗</Button>
            <Button variant="outline" onClick={() => setAmount(25)}>
              恢复默认
            </Button>
            <Button disabled>加载中…</Button>
          </div>
        </Section>
        <Section eyebrow="03 / FEEDBACK" title="状态不只依赖颜色">
          <div className="toolbar">
            <Badge>✓ 已保存</Badge>
            <Badge variant="outline">○ 未应用</Badge>
            <Badge variant="secondary">● 编辑中</Badge>
            <Badge variant="destructive">! 校验错误</Badge>
          </div>
          <Alert variant="destructive">
            <AlertTitle>示例：配置与来源不兼容</AlertTitle>
            <AlertDescription>
              该来源不支持陀螺仪。保留设置，切换来源或明确关闭对应功能。
            </AlertDescription>
          </Alert>
          <div className="empty-preview">
            <h3>尚未添加映射</h3>
            <p>点选实体输入，然后添加第一个行为。</p>
          </div>
          <p className="hint">
            Tab 可遍历控件；焦点始终可见。弹窗按 Escape
            关闭，关闭后返回触发按钮。
          </p>
        </Section>
      </div>
      <Dialog open={modal} onOpenChange={setModal}>
        <DialogContent>
          <DialogHeader>
            <DialogTitle>这是危险操作确认样本</DialogTitle>
            <DialogDescription>
              真实产品会说明对象与后果。原型不会删除任何配置。
            </DialogDescription>
          </DialogHeader>
          <DialogFooter>
            <Button variant="outline" onClick={() => setModal(false)}>
              取消
            </Button>
            <Button variant="destructive" onClick={() => setModal(false)}>
              确认（演示）
            </Button>
          </DialogFooter>
        </DialogContent>
      </Dialog>
    </>
  );
}
export {Diagnostics} from './Diagnostics';
