import {outputName} from "./outputName";
import {CameraIcon} from './CameraIcon';
import {OutputSnapshotScope} from './OutputMonitor';
import {useInputSnapshot} from './InputMonitor';
import {outputAsset} from "./deviceAssets";
import { useEffect, useState, type ReactNode } from "react";
import { Button } from "@/components/ui/button";
import { Switch } from "@/components/ui/switch";
import { Segments } from "./controls";
import { padTargets, mappingPadTargets, mouseTargets, labelTarget, cameraTargets } from "./capabilities";
import { ControllerArt, type ArtControl } from "./ControllerArt";
import { EntityList, CategoryTabs, categoryLabels } from "./EntityList";
import { KeyboardArt, keyboardLayout } from "./KeyboardArt";
import { MouseArt } from "./MouseArt";
import { CaptureDialog } from "./CaptureDialog";
function MouseOutputAction({id,label,selected,onSelect}:{id:string;label:string;selected:boolean;onSelect:(id:string)=>void}){
 const live=useInputSnapshot();
 return <Button data-control={id} className={live?.buttons.includes(id)?'physically-down':''} variant={selected?'secondary':'outline'} onClick={()=>onSelect(id)}>{label}</Button>;
}
export function OutputPicker({
  output,
  captureAction,
  value,
  onSelect,
  inputType,
  mapped = [],
  onCategoryChange,
  onPageChange,
}: {
  output: string;
  captureAction?: ReactNode;
  value: string;
  onSelect: (id: string) => void;
  inputType?: string;
  mapped?: string[];
  onCategoryChange?: () => void;
  onPageChange?: (v: string) => void;
}) {
  const [tab, setTab] = useState("pad"),
    [capture, setCapture] = useState(""),
    [category, setCategory] = useState("all"),
    [combo, setCombo] = useState(false),
    [comboKeys, setComboKeys] = useState<string[]>([]);
  useEffect(() => {
    if (value)
      setTab(
        cameraTargets.some(t=>t.id===value) ? "flick" : value.startsWith("pad:")
          ? "pad"
          : value.startsWith("key:")
            ? "keyboard"
            : "mouse",
      );
  }, [value]);
  useEffect(() => {
    onPageChange?.(
      ({ pad: "虚拟手柄", keyboard: "键盘", mouse: "鼠标", flick:"视角" }[tab] ?? tab) +
        " · " +
        (tab === "pad" ? categoryLabels[category] : "全部"),
    );
  }, [tab, category, onPageChange]);

  function selectKey(k: string) {
    if (combo)
      setComboKeys((old) =>
        old.includes(k) ? old.filter((x) => x !== k) : [...old, k],
      );
    else onSelect("key:" + k);
  }
  const visiblePad = mappingPadTargets(output).filter(
    (t) => category === "all" || t.kind === category || (category==="stick"&&t.kind==="axis"),
  );
  const controls: ArtControl[] = visiblePad.filter(t=>t.kind!=='axis').map((t) => ({
    id: t.id,inputKind:t.kind,
    label: t.kind === "stick" ? (t.id.includes("left") ? "L" : "R") : t.label,
    name: "输出 " + t.label,
    x: t.x!,
    y: t.id === "pad:touch" ? 148 : t.y!,

  }));
  return (
    <OutputSnapshotScope output={output}><div className="output-picker" aria-busy={!!capture}>
      <div className="mapping-category-tools"><Segments
        label="输出类型"
        value={tab}
        onChange={(v) => {
          setTab(v);
          setComboKeys([]);
          onCategoryChange?.();
          if(v==="flick")onSelect(inputType==="stick"?"mouse:flick":"mouse:angle");
        }}
        items={[
          { value: "pad", label: "虚拟手柄" },
          { value: "keyboard", label: "键盘" },
          { value: "mouse", label: "鼠标" },
          {value:"flick",label:"视角"},
        ]}
      />
      {captureAction}</div>
      {tab === "pad" ? (
        <>
          <CategoryTabs
            label="输出类别"
            value={category}
            onChange={setCategory}
          />
          <p className="hint">
            {outputName(output)} · 扳机按目标实际能力区分数字按键与单轴。
          </p>
          {padTargets(output).length ? (
            <ControllerArt
              asset={outputAsset(output)}
              controls={controls}
              selected={value.replace(/-(x|y)$/,'')}
              mapped={mapped.map(id=>id.replace(/-(x|y)$/, ''))}
              onSelect={onSelect}
              label={output + " 输出控件"}
              className="target-pad"
            />
          ) : (
            <p className="empty-note">
              仅键鼠目标不包含虚拟手柄，请切换键盘或鼠标。
            </p>
          )}
        </>
      ) : tab === "keyboard" ? (
        <>
          <div className="row">
            <label className="row">
              多键组合
              <Switch
                checked={combo}
                onCheckedChange={(v) => {
                  setCombo(v);
                  setComboKeys([]);
                }}
                aria-label="多键组合"
              />
            </label>
            <Button
              className={onPageChange ? "legacy-capture" : ""}
              variant="outline"
              size="sm"
              onClick={() => setCapture("keyboard")}
            >
              录入键盘目标
            </Button>
          </div>
          <KeyboardArt
            value={combo ? "" : value}
            selected={comboKeys}
            mapped={mapped}
            onSelect={selectKey}
          />
          {combo && (
            <div className="toolbar">
              <span>{comboKeys.join(" + ") || "点选组合中的键"}</span>
              <Button
                disabled={!comboKeys.length}
                size="sm"
                onClick={() => onSelect("key:" + comboKeys.join("+"))}
              >
                选用组合
              </Button>
            </div>
          )}
        </>
      ) : tab === "flick" ? <div className="flick-destination"><div className="toolbar">{cameraTargets.map(({id,label:name})=><button className="visual-key" aria-pressed={value===id} key={id} onClick={()=>onSelect(id)}><CameraIcon target={id}/><span>{name}</span></button>)}</div><p>FlickStick 与 Flick 用于摇杆；旋转角度与视角回中用于按键或扳机。</p><p className="hint">在下方确认与陀螺仪共享的360°标定。</p></div> : (
        <>
          <div className="mouse-visual" role="group" aria-label="可点击鼠标">
            <MouseArt value={value} onSelect={onSelect} mapped={mapped} />
            <div className="mouse-actions">
              {mouseTargets.slice(5).map((t) => (
                <MouseOutputAction
                  key={t.id}
                  id={t.id} label={t.label} selected={value===t.id} onSelect={onSelect}
                />
              ))}

              <Button
                className={onPageChange ? "legacy-capture" : ""}
                variant="outline"
                onClick={() => setCapture("mouse")}
              >
                录入鼠标目标
              </Button>
            </div>
          </div>
          <p className="hint">
            按钮、滚轮事件与连续移动分别检查，不会自动互转。
          </p>
        </>
      )}
      <EntityList
        label="输出目标列表"
        hierarchical={tab==="pad"}
        selected={
          tab === "keyboard" && combo ? comboKeys.map((k) => "key:" + k) : []
        }
        value={tab === "keyboard" && combo ? "" : value}
        mapped={mapped}
        onSelect={(id) =>
          tab === "keyboard" ? selectKey(id.slice(4)) : onSelect(id)
        }
        items={
          tab === "pad"
            ? visiblePad
            : tab === "keyboard"
              ? [
                  ...new Map(
                    keyboardLayout.map((k) => [
                      k.id,
                      {
                        id: "key:" + k.id,
                        label: k.id.startsWith("Numpad")
                          ? "数字区 " + k.label
                          : k.label,
                        kind: "digital",
                      },
                    ]),
                  ).values(),
                ]
              : tab === "flick" ? cameraTargets : mouseTargets
        }
      />
      {tab === "pad" &&
        value.startsWith("pad:") &&
        !visiblePad.some((t) => t.id === value) && (
          <p className="hint">当前目标已保留，但不属于所选类别。</p>
        )}
      <div className="target-selection">
        当前输出 <strong>{labelTarget(value, output)}</strong>
        <small>{value}</small>
      </div>
      {capture && (
        <CaptureDialog
          kind={capture}
          output={output}
          onClose={() => setCapture("")}
          onConfirm={onSelect}
        />
      )}
    </div></OutputSnapshotScope>
  );
}
