import './mapping-pane-layout.css';
import {
  useEffect,
  useLayoutEffect,
  useRef,
  useState,
  type ReactNode,
} from "react";
import type { GroupImperativeHandle } from "react-resizable-panels";
export function useMappingFocus() {
  const [focus, setFocus] = useState("input"),
    [manual, setManual] = useState(false),
    [narrow, setNarrow] = useState(innerWidth < 1050),
    [moving, setMoving] = useState(false);
  const group = useRef<GroupImperativeHandle>(null),
    frame = useRef(0),
    mode = useRef("input"),
    last = useRef(70);
  useEffect(() => {
    const resize = () => setNarrow(innerWidth < 1050);
    addEventListener("resize", resize);
    return () => {
      removeEventListener("resize", resize);
      cancelAnimationFrame(frame.current);
    };
  }, []);
  function zoom(side: string, explicit = false) {
    if (manual && !explicit) return;
    if (explicit) setManual(false);
    if (mode.current === side && !manual) return;
    mode.current = side;
    setFocus(side);
    cancelAnimationFrame(frame.current);
    if (narrow) {
      setMoving(false);
      return;
    }
    const start = group.current?.getLayout().input ?? last.current,
      end = side === "input" ? 70 : side === "output" ? 30 : 50;
    last.current = end;
    if (matchMedia("(prefers-reduced-motion: reduce)").matches) {
      group.current?.setLayout({ input: end, output: 100 - end });
      setMoving(false);
      return;
    }
    const began = performance.now();
    setMoving(true);
    const advance = (now: number) => {
      const t = Math.min(1, (now - began) / 210),
        v = start + (end - start) * (1 - Math.pow(1 - t, 3));
      group.current?.setLayout({ input: v, output: 100 - v });
      if (t < 1) frame.current = requestAnimationFrame(advance);
      else setMoving(false);
    };
    frame.current = requestAnimationFrame(advance);
  }
  useEffect(() => {
    cancelAnimationFrame(frame.current);
    setMoving(false);
    if (!narrow)
      group.current?.setLayout({
        input: last.current,
        output: 100 - last.current,
      });
  }, [narrow]);
  function resizeManually() {
    cancelAnimationFrame(frame.current);
    setMoving(false);
    setManual(true);
    // Dragging resizes the panes without introducing a third display mode.
  }
  const effective = narrow && focus === "balanced" ? "input" : focus;
  return {
    focus,
    manual,
    narrow,
    moving,
    group,
    zoom,
    resizeManually,
    inputCollapsed: effective === "output",
    outputCollapsed: effective === "input",
  };
}
export function MappingPane({
  side,
  collapsed,
  focused,
  moving = false,
  editing = false,
  onFocus,
  summary,
  action,
  children,
}: {
  side: "input" | "output";
  collapsed: boolean;
  focused: boolean;
  moving?: boolean;
  editing?: boolean;
  onFocus: () => void;
  summary: ReactNode;
  action?: ReactNode;
  children: ReactNode;
}) {
  const pane = useRef<HTMLElement>(null);
  const wasCollapsed = useRef(collapsed);
  const dismissingList = useRef(false);
  const revealPending = useRef(false);
  useLayoutEffect(() => {
    if (wasCollapsed.current && !collapsed) revealPending.current = true;
    wasCollapsed.current = collapsed;
    if (!moving && !collapsed && revealPending.current) {
      revealPending.current = false;
      const main = document.getElementById("main-content");
      if (main && pane.current) {
        const top =
          pane.current.getBoundingClientRect().top -
          main.getBoundingClientRect().top +
          main.scrollTop -
          16;
        main.scrollTo({ top: Math.max(0, top), behavior: "instant" });
      }
    }
  }, [collapsed, moving]);
  return (
    <section
      ref={pane}
      className={`mapping-side ${side}-side ${focused ? "is-focused" : ""} ${collapsed ? "is-summary" : ""}`}
      onPointerDownCapture={() => {
        // Remember the popup before Radix dismisses it on pointer-down.
        dismissingList.current=!!document.querySelector('[data-radix-popper-content-wrapper], [role="listbox"], [role="combobox"][aria-expanded="true"]');
      }}
      onClick={(e) => {
        if(dismissingList.current){dismissingList.current=false;return;}
        if((e.target as Element).closest('button,input,select,textarea,label,summary,a,[role="dialog"],[role="listbox"],[role="combobox"],[data-radix-popper-content-wrapper]'))return;
        onFocus();
      }}
      onKeyDown={(e) => {
        if (e.target === e.currentTarget && (e.key === "Enter" || e.key === " ")) onFocus();
      }}
    >
      <div className="mapping-panel-content">
        {collapsed && (
          <div className="compact-summary" data-summary={side}>
            {summary}

          </div>
        )}
        <div className="expanded-panel" data-panel={side} hidden={collapsed}>
          {children}
        </div>
      </div>
      {action && (
        <div
          className="panel-capture-action"
          onClick={(e) => e.stopPropagation()}
        >
          {action}
        </div>
      )}
    </section>
  );
}
