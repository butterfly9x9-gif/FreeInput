import {outputName} from "./outputName";
import {blankProfile} from './blankProfile';
import {convertOutput,removeMapping} from './outputConversion';
import { useState } from "react";
import { Button } from "@/components/ui/button";
import { Switch } from "@/components/ui/switch";
import {
  Dialog,
  DialogContent,
  DialogHeader,
  DialogTitle,
  DialogDescription,
  DialogFooter,
} from "@/components/ui/dialog";
import { Choice, NumberField } from "./controls";
import { conversionRows, conversionChoices, labelTarget } from "./capabilities";
import type { Workspace } from "./state";
export function ConversionDialog({
  ws,
  next,
  onClose,
}: {
  ws: Workspace;
  next: string;
  onClose: () => void;
}) {
  const [principle, setPrinciple] = useState("物理位置"),
    [ack, setAck] = useState(false),
    [threshold, setThreshold] = useState(50),
    [manual, setManual] = useState<Record<string, string>>({});
  const rows = conversionRows(ws.draft, next, principle),
    lossy = rows.some((r) => r.level === "有损转换" && manual[r.id]!==removeMapping),
    unresolved = rows.some((r) => !r.to && !manual[r.id]);
  return (
    <Dialog
      open
      onOpenChange={(v) => {
        if (!v) onClose();
      }}
    >
      <DialogContent className="conversion-dialog">
        <DialogHeader>
          <DialogTitle>
            转换预览 · {outputName(ws.draft.output)} → {outputName(next)}
          </DialogTitle>
          <DialogDescription>
            可逐项转换旧映射，也可直接新建空白配置，从头设置。已保存的原配置保留。
          </DialogDescription>
        </DialogHeader>
        <Choice
          label="面键转换原则"
          value={principle}
          options={["物理位置", "按键标签", "功能语义"]}
          onChange={(v) => {
            setPrinciple(v);
            setManual({});
          }}
          help="位置按南/东/西/北对应；标签按名称对应；游戏功能语义无法自动推断。"
        />
        <div className="conversion-list">
          {rows.length ? (
            rows.map((r) => (
              <div className="conversion-row" key={r.id}>
                <span
                  className={"level " + (r.level === "有损转换" ? "warn" : "")}
                >
                  {r.level}
                </span>
                <strong>
                  {r.before} →{" "}
                  {manual[r.id]===removeMapping?"不映射":manual[r.id] ? labelTarget(manual[r.id], next) : r.after}
                </strong>
                <p className="hint">{r.reason}</p>
                {(!r.to || r.level==='有损转换') && (
                  <label className="field">
                    <span>{r.label || r.before} · 转换处理</span>
                    <select aria-label={(r.label || r.before)+' · 转换处理'} value={manual[r.id] || ''}
                      onChange={e=>setManual(old=>({...old,[r.id]:e.target.value}))}>
                      <option value="">{r.to?'按下方阈值转换':'请选择处理方式'}</option>
                      <option value={removeMapping}>不映射（从副本移除）</option>
                      {!r.to&&conversionChoices(ws.draft,r,next).map(t=><option key={t.id} value={t.id}>{t.label}</option>)}
                    </select>
                    <small className="hint">只修改转换后的副本；原配置中的映射保留。</small>
                  </label>
                )}
              </div>
            ))
          ) : (
            <p>没有虚拟绑定需要转换。</p>
          )}
        </div>
        {lossy && (
          <>
            <NumberField
              label="数字扳机触发阈值"
              value={threshold}
              min={1}
              max={99}
              unit="%"
              onChange={setThreshold}
              help="扳机达到此行程时按下，松回阈值以下时释放。"
            />
            <label className="row">
              <Switch
                checked={ack}
                onCheckedChange={setAck}
                aria-label="接受模拟行程损失"
              />
              我理解并接受此副本失去模拟行程
            </label>
          </>
        )}
        <DialogFooter>
          <Button variant="outline" onClick={onClose}>
            取消转换
          </Button>
          <Button variant="outline" onClick={()=>{if(ws.replace(blankProfile(ws.draft.device,next))!==false)onClose()}}>
            直接新建空白配置
          </Button>
          <Button
            disabled={unresolved || (lossy && !ack)}
            onClick={() => {
              const d = convertOutput(ws.draft,next,principle,manual,threshold);
              if(ws.replace(d, d.name + " · " + next)!==false)onClose();
            }}
          >
            生成配置副本
          </Button>
        </DialogFooter>
      </DialogContent>
    </Dialog>
  );
}
