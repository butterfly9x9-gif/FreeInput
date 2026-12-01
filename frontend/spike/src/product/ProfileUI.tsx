import {outputName} from "./outputName";
import {realBackend} from './runtimeMode';
import { useState } from "react";
import { Button } from "@/components/ui/button";
import { Input } from "@/components/ui/input";
import { Field, FieldLabel, FieldGroup } from "@/components/ui/field";
import {
  Dialog,
  DialogContent,
  DialogHeader,
  DialogTitle,
  DialogDescription,
  DialogFooter,
} from "@/components/ui/dialog";
import { parseDraft } from "./model";
import {blankProfile} from './blankProfile';
import { Section } from "./controls";
import type { Workspace } from "./state";
export function ProfileUI({
  ws,
  compact = false,
}: {
  ws: Workspace;
  compact?: boolean;
}) {
  const [mode, setMode] = useState(""),
    [text, setText] = useState(""),
    [error, setError] = useState("");
  const content = (
    <>
      <div className="toolbar">
        <Button
          size="sm"
          variant="outline"
          onClick={() =>
            ws.replace(blankProfile(ws.draft.device,ws.draft.output))
          }
        >
          新建配置
        </Button>
        <Button
          size="sm"
          variant="outline"
          onClick={() => ws.replace(ws.draft, ws.draft.name + " 副本")}
        >
          复制配置
        </Button>
        <Button
          size="sm"
          variant="outline"
          onClick={() => {
            setText("");
            setError("");
            setMode("import");
          }}
        >
          导入配置
        </Button>
        {(
          <Button
            size="sm"
            variant="outline"
            onClick={() => {
              setText(
                JSON.stringify(
                  { schema: "mapper-ux-demo/2.1", draft: ws.draft },
                  null,
                  2,
                ),
              );
              setMode("export");
            }}
          >
            导出配置
          </Button>
        )}
      </div>
      {!compact && (
        <>
          <FieldGroup>
            <Field>
              <FieldLabel htmlFor="profile-name">当前配置名称</FieldLabel>
              <Input
                id="profile-name"
                value={ws.draft.name}
                onChange={(e) =>
                  ws.edit((d) => {
                    d.name = e.target.value;
                  })
                }
              />
            </Field>
          </FieldGroup>
          <div className="library-list">
            {ws.library.map((p) => (
              <div className="profile-library-row" key={p.id}>
                <div>
                  <strong translate="no">{p.draft.name}</strong>
                  <p className="hint">{outputName(p.draft.output)}</p>
                </div>
                <div className="profile-library-actions"><Button
                  variant="outline"
                  onClick={() => ws.selectProfile(p.id)}
                >
                  打开配置
                </Button>
                <Button variant="outline" className="profile-delete" onClick={()=>ws.deleteProfile(p.id)}>删除配置</Button></div>
              </div>
            ))}
          </div>
        </>
      )}
      <Dialog
        open={!!mode}
        onOpenChange={(v) => {
          if (!v) setMode("");
        }}
      >
        <DialogContent>
          <DialogHeader>
            <DialogTitle>
              {mode === "import" ? (realBackend?"导入编辑草稿":"导入原型配置") : (realBackend?"导出编辑草稿":"导出原型配置")}
            </DialogTitle>
            <DialogDescription>
              编辑草稿交换格式；不等于正式 Profile。保存时由原生服务生成、校验并保存正式 Profile。导入不会启动映射。
            </DialogDescription>
          </DialogHeader>
          <textarea
            className="json-editor"
            aria-label="原型配置 JSON"
            value={text}
            readOnly={mode === "export"}
            onChange={(e) => setText(e.target.value)}
          />
          {error && <p role="alert">{error}</p>}
          <DialogFooter>
            <Button variant="outline" onClick={() => setMode("")}>
              取消
            </Button>
            <Button
              onClick={() => {
                if (mode === "import") {
                  try {
                    ws.replace(parseDraft(text));
                    setMode("");
                  } catch (e) {
                    setError(String(e));
                  }
                } else setMode("");
              }}
            >
              {mode === "import" ? "校验并导入" : "完成"}
            </Button>
          </DialogFooter>
        </DialogContent>
      </Dialog>
    </>
  );
  return compact ? (
    content
  ) : (
    <Section
      eyebrow="配置库"
      title="配置库"
      description="管理已保存的配置。删除配置不会改变当前运行快照。"
    >
      {content}
    </Section>
  );
}

