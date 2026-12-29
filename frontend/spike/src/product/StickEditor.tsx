import {isFieldsetDisabled,useFieldsetDisabled} from '@/components/ui/fieldset-disabled';
import {CurveBend} from './CurveBend';
import {sampledCurve,responseAt,applyIntervalBend,curvePointLabel} from './responseCurve';
import {FlickSettings} from './FlickSettings';
import { useEffect, useState } from "react";
import { Plus, RotateCcw, Trash2 } from "lucide-react";
import { Button } from "@/components/ui/button";
import { Input } from "@/components/ui/input";
import { FieldGroup } from "@/components/ui/field";

import { Section, NumberField, Segments } from "./controls";
import type { StickSettings } from "./model";
export function StickEditor({
  value: s,
  onChange,
  flick = false,
  control = false,
  deadzoneOnly=false,curveOnly=false,
}: {
  value: StickSettings;
  onChange: (s: StickSettings) => void;
  flick?: boolean;
  control?:boolean;
  deadzoneOnly?:boolean;curveOnly?:boolean;
}) {
  const ws = {
    edit: (fn: (d: { stick: StickSettings }) => void) => {
      const d = { stick: structuredClone(s) };
      fn(d);
      onChange(d.stick);
    },
  };
  const {ref:svg,disabled}=useFieldsetDisabled<SVGSVGElement>();
  const [selected, setSelected] = useState(1),
    [drag, setDrag] = useState(false);

  useEffect(()=>{if(disabled)setDrag(false)},[disabled]);
  const move = (x: number, y: number, index = selected) =>
    ws.edit((d) => {
      if(isFieldsetDisabled(svg.current))return;
      const a = d.stick.points;
      if (index < 0 || index >= a.length || !Number.isFinite(x + y))
        return;
      a[index] = {
        ...a[index],
        x: index===0?0:index===a.length-1?1:Math.max(a[index - 1].x + 0.01, Math.min(a[index + 1].x - 0.01, x)),
        y: Math.max(index? a[index - 1].y:0, Math.min(index<a.length-1?a[index + 1].y:1, y)),
      };
    });
  if(flick)return <FlickSettings value={s.flickTuning} onChange={v=>onChange({...s,flickTuning:v})}/>;
  return (
    <div className="stick-output-editor">
      {!flick && !deadzoneOnly && (
        <Section
          title={control?"控件响应曲线":"输出响应曲线"}
          description={control?"作用于当前控件的所有映射。组合控件先合并来源，再统一处理死区和曲线。":"拖动曲线节点，或用方向键与数值精确编辑。仅作用于当前映射，保存关系后生效。"}
          action={
            <Button
              variant="outline"
              onClick={() =>
                ws.edit((d) => {
                  d.stick.points = [
                    { x: 0, y: 0 },
                    { x: 1, y: 1 },
                  ];
                })
              }
            >
              <RotateCcw data-icon="inline-start" />
              线性
            </Button>
          }
        >
          <div className="curve-wrap">
            <span className="axis-y">输出强度</span>
            <svg
              ref={svg}
              viewBox="0 0 420 340"
              aria-label="响应曲线编辑器"
              onPointerMove={(e) => {
                if(isFieldsetDisabled(e.currentTarget)){setDrag(false);return}
                if (!drag || !svg.current) return;
                const p = svg.current.createSVGPoint();
                p.x = e.clientX;
                p.y = e.clientY;
                const q = p.matrixTransform(
                  svg.current.getScreenCTM()!.inverse(),
                );
                move((q.x - 35) / 350, 1 - (q.y - 25) / 270);
              }}
              onPointerUp={() => setDrag(false)}
              onPointerCancel={() => setDrag(false)}
            >
              {[0, 0.25, 0.5, 0.75, 1].map((v) => (
                <g key={v}><text x="31" y={299-v*270} textAnchor="end" fill="var(--muted-foreground)" fontSize="10">{v*100}%</text>
                  <path
                    d={`M35 ${295 - v * 270}H385 M${35 + v * 350} 25V295`}
                    stroke="var(--border)"
                  />
                  <text
                    x={35 + v * 350}
                    y="320"
                    fill="var(--muted-foreground)"
                    fontSize="11"
                  >
                    {Math.round(v * 100)}%
                  </text>
                </g>
              ))}
              <path
                d="M35 295L385 25"
                stroke="var(--muted-foreground)"
                strokeDasharray="4 6"
                opacity=".4"
              />
              <path
                d={
                  sampledCurve(s.points,x=>35+x*350,y=>295-y*270)
                }
                fill="none"
                stroke="var(--primary)"
                strokeWidth="3"
              />
              {s.points.map((p, i) => (
                <circle
                  key={i}
                  tabIndex={disabled?-1:0}
                  aria-disabled={disabled||undefined}
                  role="slider"
                  aria-label={"曲线" + curvePointLabel(i,s.points.length)}
                  aria-valuenow={p.y * 100}
                  aria-valuemin={0}
                  aria-valuemax={100}
                  cx={35 + p.x * 350}
                  cy={295 - p.y * 270}
                  r={selected === i ? 8 : 6}
                  fill={selected === i ? "var(--primary)" : "var(--card)"}
                  stroke="var(--primary)"
                  strokeWidth="2"
                  onFocus={e => {if(!isFieldsetDisabled(e.currentTarget))setSelected(i)}}
                  onPointerDown={(e) => {
                    if(isFieldsetDisabled(e.currentTarget))return;
                    setSelected(i);
                    setDrag(true);
                    e.currentTarget.setPointerCapture(e.pointerId);
                  }}
                  onKeyDown={(e) => {
                    if(isFieldsetDisabled(e.currentTarget))return;
                    if (e.key.startsWith("Arrow")) {
                      e.preventDefault();
                      move(
                        p.x +
                          (e.key === "ArrowRight"
                            ? 0.01
                            : e.key === "ArrowLeft"
                              ? -0.01
                              : 0),
                        p.y +
                          (e.key === "ArrowUp"
                            ? 0.01
                            : e.key === "ArrowDown"
                              ? -0.01
                              : 0),
                        i,
                      );
                    }
                  }}
                />
              ))}
            </svg>
            <span className="axis-x">实体摇杆输入</span>
          </div>
          <CurveBend key={s.points.length} labels={s.points.map((_,i)=>curvePointLabel(i,s.points.length))} bends={s.points.slice(0,-1).map(p=>p.bend)} onChange={(start,end,v)=>ws.edit(d=>{d.stick.points=applyIntervalBend(d.stick.points,start,end,v)})}/>
          <div className="curve-smooth-action"><Button variant="outline" disabled={selected<=0||selected>=s.points.length-1} aria-pressed={!!s.points[selected]?.smooth} onClick={()=>ws.edit(d=>{d.stick.points[selected].smooth=!d.stick.points[selected].smooth})}>{s.points[selected]?.smooth?'取消平滑相接':'自动平滑相接'}</Button><p className="hint">选中中间控制点，使两侧曲线自然相接并保留节点位置。调整该范围的弯曲程度会解除自动平滑。</p></div>
          <div className="point-table">
            <div className="row">
              <h3>控制点</h3>
              <Button
                variant="outline"
                size="sm"
                disabled={s.points.length >= 8}
                onClick={() =>
                  ws.edit((d) => {
                    const a = d.stick.points;
                    let i = 0;
                    for (let j = 1; j < a.length - 1; j++)
                      if (a[j + 1].x - a[j].x > a[i + 1].x - a[i].x) i = j;
                    const x=(a[i].x+a[i+1].x)/2,y=responseAt(a,x),k=2**((a[i].bend??0)/25);
                    // Split the same rational arc without changing its response.
                    const left=25*Math.log2(2*k/(k+1)),right=25*Math.log2((k+1)/2);
                    a[i].bend=left;a.splice(i+1,0,{x,y,bend:right});
                    setSelected(i + 1);
                  })
                }
              >
                <Plus data-icon="inline-start" />
                添加节点
              </Button>
            </div>
            {s.points.map((p, i) => (
              <div key={i} className="point-row">
                <span>{curvePointLabel(i,s.points.length)}</span>
                <Input
                  aria-label={curvePointLabel(i,s.points.length) + "输入"}
                  type="number"
                  min="0"
                  max="1"
                  step=".01"
                  disabled={i === 0 || i === s.points.length - 1}
                  value={p.x}
                  onFocus={e => {if(!isFieldsetDisabled(e.currentTarget))setSelected(i)}}
                  onChange={(e) => move(Number(e.target.value), p.y, i)}
                />
                <Input
                  aria-label={curvePointLabel(i,s.points.length) + "输出"}
                  type="number"
                  min="0"
                  max="1"
                  step=".01"
                  value={p.y}
                  onFocus={e => {if(!isFieldsetDisabled(e.currentTarget))setSelected(i)}}
                  onChange={(e) => move(p.x, Number(e.target.value), i)}
                />
                <Button
                  variant="ghost"
                  size="icon"
                  aria-label={"删除" + curvePointLabel(i,s.points.length)}
                  disabled={i === 0 || i === s.points.length - 1}
                  onClick={() => {
                    ws.edit((d) => {
                      d.stick.points[i-1].bend=0;
                      d.stick.points.splice(i, 1);
                    });
                    setSelected(1);
                  }}
                >
                  <Trash2 />
                </Button>
              </div>
            ))}
          </div>
        </Section>
      )}
      {!curveOnly&&<Section
        title={control?"控件死区":flick ? "Flick 转向范围" : "输出有效范围"}
      >
        <FieldGroup>
          <NumberField
            label="内死区"
            value={s.inner}
            max={s.outer - 1}
            unit="%"
            onChange={(v) =>
              ws.edit((d) => {
                d.stick.inner = v;
              })
            }
            help="中心范围内不输出；增大可减少漂移，但减少细微操作范围。"
          />
          <NumberField
            label="外死区边界"
            value={s.outer}
            min={s.inner + 1}
            max={100}
            unit="%"
            onChange={(v) =>
              ws.edit((d) => {
                d.stick.outer = v;
              })
            }
            help="达到此位置视为满量程。"
          />
          <div className="deadzone-preview">
            <div style={{ width: 120, height: 120 }}>
              <i style={{ width: s.inner + "%", height: s.inner + "%" }} />
            </div>
            <p className="hint">范围示意 · 未接入实时位置</p>
          </div>
          {flick && (
            <p className="hint">
              Flick 是摇杆到鼠标转向的输出模式。复用 Gyro 的权威 360°
              标定；在上方确认后同步到空间瞄准。本原型不生成真实鼠标运动。
            </p>
          )}
        </FieldGroup>
      </Section>}
    </div>
  );
}
