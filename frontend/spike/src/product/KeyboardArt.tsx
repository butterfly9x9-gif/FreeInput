import {useInputSnapshot} from './InputMonitor';
import { useEffect, useState } from "react";
import { Button } from "@/components/ui/button";
type Key = {
  id: string;
  label: string;
  x: number;
  y: number;
  w: number;
  h?: number;
};
const labels: Record<string, string> = {
  Escape: "Esc",
  Backspace: "Backspace",
  Control: "Ctrl",
  ArrowUp: "↑",
  ArrowDown: "↓",
  ArrowLeft: "←",
  ArrowRight: "→",
  Delete: "Del",
  Insert: "Ins",
  PageUp: "PgUp",
  PageDown: "PgDn",
  PrintScreen: "PrtSc",
  ScrollLock: "ScrLk",
};
/** ANSI geometry. IDs follow the existing prototype keyboard target vocabulary. */
export const keyboardLayout: Key[] = [];
function row(y: number, items: (string | [string, number])[], start = 18) {
  let x = start;
  for (const item of items) {
    const [id, w] = typeof item === "string" ? [item, 1] : item;
    keyboardLayout.push({ id, label: labels[id] ?? id, x, y, w: w * 42 - 4 });
    x += w * 42;
  }
}
row(24, ["Escape"]);
row(24, ["F1", "F2", "F3", "F4"], 102);
row(24, ["F5", "F6", "F7", "F8"], 291);
row(24, ["F9", "F10", "F11", "F12"], 480);
row(86, [
  "`",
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
  "-",
  "=",
  ["Backspace", 2],
]);
row(134, [
  ["Tab", 1.5],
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
  "[",
  "]",
  ["Backslash", 1.5],
]);
row(182, [
  ["CapsLock", 1.75],
  "A",
  "S",
  "D",
  "F",
  "G",
  "H",
  "J",
  "K",
  "L",
  ";",
  "'",
  ["Enter", 2.25],
]);
row(230, [
  ["Shift", 2.25],
  "Z",
  "X",
  "C",
  "V",
  "B",
  "N",
  "M",
  ",",
  ".",
  "/",
  ["Shift", 2.75],
]);
row(278, [
  ["Control", 1.25],
  ["Meta", 1.25],
  ["Alt", 1.25],
  ["Space", 6.25],
  ["Alt", 1.25],
  ["Meta", 1.25],
  ["ContextMenu", 1.25],
  ["Control", 1.25],
]);
row(24, ["PrintScreen", "ScrollLock", "Pause"], 664);
row(86, ["Insert", "Home", "PageUp"], 664);
row(134, ["Delete", "End", "PageDown"], 664);
row(230, ["ArrowUp"], 706);
row(278, ["ArrowLeft", "ArrowDown", "ArrowRight"], 664);
row(86, ["NumLock", "NumpadDivide", "NumpadMultiply", "NumpadSubtract"], 810);
row(134, ["Numpad7", "Numpad8", "Numpad9", "NumpadAdd"], 810);
row(182, ["Numpad4", "Numpad5", "Numpad6"], 810);
row(230, ["Numpad1", "Numpad2", "Numpad3", "NumpadEnter"], 810);
row(278, [["Numpad0", 2], "NumpadDecimal"], 810);
for (const k of keyboardLayout) {
  if (k.id === "NumpadAdd" || k.id === "NumpadEnter") k.h = 92;
  if (k.id.startsWith("Numpad"))
    k.label = k.id
      .slice(6)
      .replace("Divide", "÷")
      .replace("Multiply", "×")
      .replace("Subtract", "−")
      .replace("Add", "+")
      .replace("Decimal", ".")
      .replace("Enter", "↵");
  if (k.id === "Backslash") k.label = "\\";
  if (k.id === "CapsLock") k.label = "Caps";
  if (k.id === "Meta") k.label = "◇";
  if (k.id === "ContextMenu") k.label = "≡";
}
export function KeyboardArt({
  value,
  selected = [],
  mapped = [],
  onSelect,
}: {
  value: string;
  selected?: string[];
  mapped?: string[];
  onSelect: (k: string) => void;
}) {
  const live=useInputSnapshot();
  const [full, setFull] = useState(true);
  useEffect(() => {
    if (value.startsWith("key:Numpad")) setFull(true);
  }, [value]);
  return (
    <div className="keyboard-device">
      <div className="keyboard-caption">
        <span>ANSI · {full ? "完整键盘" : "紧凑布局"}</span>
        <Button size="sm" variant="ghost" onClick={() => setFull(!full)}>
          {full ? "收起数字区" : "展开数字区"}
        </Button>
      </div>
      <svg
        viewBox={`0 0 ${full ? 996 : 810} 344`}
        role="group"
        aria-label="可点击键盘"
        className="keyboard-art visual22 visual24"
      >
        <rect
          x="2"
          y="2"
          width={full ? 992 : 806}
          height="340"
          rx="14"
          className="keyboard-shell"
        />
        <path d={`M18 73H${full ? 978 : 792}`} className="art-seam" />
        {keyboardLayout
          .filter((k) => full || k.x < 810)
          .map((k, i) => (
            <g
              key={i}
              role="button"
              tabIndex={0}
              aria-label={"键盘 " + k.id}
              aria-pressed={value === "key:" + k.id || selected.includes(k.id)}
              className={
                "art-control " + (live?.buttons.includes("key:"+k.id)?"physically-down ":"")+
                (value === "key:" + k.id || selected.includes(k.id)
                  ? "selected "
                  : "") +
                (mapped.includes("key:" + k.id) ? "mapped" : "")
              }
              onClick={() => onSelect(k.id)}
              onKeyDown={(e) => {
                if (e.key === "Enter" || e.key === " ") {
                  e.preventDefault();
                  onSelect(k.id);
                }
              }}
            >
              <title>
                {k.id}
                {mapped.includes("key:" + k.id) ? " · 已映射" : ""}
              </title>
              <rect
                x={k.x}
                y={k.y + 3}
                width={k.w}
                height={k.h ?? 40}
                rx="5"
                className="key-bed"
              />
              <rect
                x={k.x}
                y={k.y}
                width={k.w}
                height={k.h ?? 40}
                rx="5"
                className="control-surface"
              />
              <text
                x={k.x + k.w / 2}
                y={k.y + (k.h ?? 40) / 2 + 4}
                textAnchor="middle"
              >
                {k.label}
              </text>
              {mapped.includes("key:" + k.id) && (
                <path
                  d={`M${k.x + 8} ${k.y + 33}h${k.w - 16}`}
                  className="mapped-mark"
                />
              )}
            </g>
          ))}
      </svg>
    </div>
  );
}
