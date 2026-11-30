type Helpers = Parameters<typeof import("./review23-test").review23>[0];
const pause = () => new Promise((r) => setTimeout(r, 280));
const visible = (e: Element) => e.getClientRects().length > 0;
const scrollable = (e: Element) =>
  /^(auto|scroll|overlay)$/.test(getComputedStyle(e).overflowY);

// 2 viewports × 3 output types × 3 focus modes × 9 checks = 162 checks.
// Programmatic scrolling verifies ownership and geometry; it is not native wheel evidence.
export async function review24(h: Helpers) {
  const { click, route, request, check, capture } = h;
  await route("mapping");
  for (const width of [1280, 760]) {
    await request("test.viewport", { width, height: 720, scale: 1 });
    for (const [type, id] of [
      ["虚拟手柄", "pad:south"],
      ["键盘", "key:Space"],
      ["鼠标", "mouse:right"],
    ]) {
      await click("输出优先");
      await click(type);
      document
        .querySelector<HTMLElement>(`.output-side [data-entity="${id}"]`)!
        .click();
      await pause();
      const target = document.querySelector(".target-selection")!.textContent;
      for (const mode of ["输入优先", "均衡", "输出优先"]) {
        await click(mode);
        const label = `24 ${width} ${type} ${mode} `;
        const main = document.getElementById("main-content")!;
        const workspace =
          document.querySelector<HTMLElement>(".focus-workspace")!;
        const descendants = [...main.querySelectorAll<HTMLElement>("*")].filter(
          visible,
        );
        const owners = [main, ...descendants].filter(
          (e) => scrollable(e) && e.scrollHeight > e.clientHeight + 1,
        );
        check(
          label + "唯一主纵向滚动",
          owners.length === 1 && owners[0] === main,
          owners.map((e) => e.id || e.className),
        );
        const panels = [...workspace.querySelectorAll<HTMLElement>("*")].filter(
          visible,
        );
        check(
          label + "内部不建立纵向滚动",
          panels.every((e) => !scrollable(e)),
          panels
            .filter(scrollable)
            .map((e) => ({
              tag: e.tagName,
              cls: String(e.className),
              overflow: getComputedStyle(e).overflow,
              height: e.clientHeight,
              scrollHeight: e.scrollHeight,
            })),
        );
        main.scrollTop = 0;
        await pause();
        const anchor = workspace.querySelector<HTMLElement>(
          ".expanded-panel:not([hidden]) [data-entity]",
        )!;
        const top = anchor.getBoundingClientRect().top;
        const footers = [
          ...workspace.querySelectorAll<HTMLElement>(".panel-capture-action"),
        ];
        const footerTops = footers.map((e) => e.getBoundingClientRect().top);
        main.scrollTop = Math.min(240, main.scrollHeight - main.clientHeight);
        await pause();
        check(
          label + "列表随主页面移动",
          main.scrollTop > 0 &&
            Math.abs(
              top - anchor.getBoundingClientRect().top - main.scrollTop,
            ) < 3,
        );
        check(
          label + "内部滚动位置为零",
          panels.every((e) => e.scrollTop === 0),
        );
        check(
          label + "滚动切换保留目标",
          document.querySelector(".target-selection")!.textContent === target &&
            document
              .querySelector(`.output-side [data-entity="${id}"]`)
              ?.getAttribute("aria-pressed") === "true",
        );
        const selectedArt = [
          ...document.querySelectorAll(
            '.output-side .art-control[aria-pressed="true"]',
          ),
        ];
        check(
          label + "列表画布选择一致",
          selectedArt.length === 1 &&
            selectedArt.every((e) => e.classList.contains("selected")),
        );
        const columnWidths = [...workspace.querySelectorAll<HTMLElement>(".mapping-side")].map(e=>e.getBoundingClientRect().width);
        check(label + "窄屏整宽或桌面分栏", width >= 1050 || columnWidths.every(w=>Math.abs(w-workspace.getBoundingClientRect().width)<3), columnWidths);
        const controls = [
          ...workspace.querySelectorAll<SVGGraphicsElement>("svg .art-control"),
        ].filter(visible);
        check(
          label + "可见热点位于画布内",
          controls.length > 0 &&
            controls.every((e) => {
              const r = e.getBoundingClientRect(),
                s = e.ownerSVGElement!.getBoundingClientRect();
              return (
                r.width > 0 &&
                r.height > 0 &&
                r.left >= s.left - 2 &&
                r.right <= s.right + 2 &&
                r.top >= s.top - 2 &&
                r.bottom <= s.bottom + 2
              );
            }),
        );
        const actions = [
          ...workspace.querySelectorAll<HTMLButtonElement>(
            ".panel-capture-action button",
          ),
        ];
        check(
          label + "双侧入口位于面板末尾随页面移动",
          actions.length === 2 &&
            actions.every((e) => {
              const panel = e.closest(".mapping-side")!;
              const footer = e.closest<HTMLElement>(".panel-capture-action")!;
              const content = panel.querySelector(".mapping-panel-content")!;
              const r = e.getBoundingClientRect(),
                side = panel.getBoundingClientRect();
              const f = footer.getBoundingClientRect();
              return (
                !e.disabled &&
                r.height > 0 &&
                r.left >= side.left - 2 &&
                r.right <= side.right + 2 &&
                panel.lastElementChild === footer &&
                getComputedStyle(footer).position === "static" &&
                f.top >= content.getBoundingClientRect().bottom - 2 &&
                Math.abs(f.bottom - side.bottom) <= 3 &&
                Math.abs(
                  footerTops[footers.indexOf(footer)] - f.top - main.scrollTop,
                ) < 3
              );
            }),
        );
        await capture(
          `ux24-${width}-${["虚拟手柄", "键盘", "鼠标"].indexOf(type)}-${["输入优先", "均衡", "输出优先"].indexOf(mode)}`,
        );
      }
    }
  }
  await request("test.viewport", { width: 1280, height: 820, scale: 1 });
  await route("home");
}
