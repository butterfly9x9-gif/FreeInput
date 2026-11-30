type Helpers = {
  click: (s: string) => Promise<void>;
  hotspot: (s: string) => Promise<void>;
  route: (s: string) => Promise<void>;
  capture: (s: string) => Promise<void>;
  check: (s: string, p: boolean, d?: unknown) => void;
  request: (s: string, p: any) => Promise<any>;
};
const pause = () => new Promise((r) => setTimeout(r, 280));
export async function review23(h: Helpers) {
  const { click, hotspot, route, capture, check, request } = h;
  await route("mapping");
  await click("输入优先");
  const tab = async (label: string, value: string) => {
    const root = document.querySelector(`[aria-label="${label}"]`)!;
    const b = [
      ...root.querySelectorAll<HTMLElement>("[role=radio],button"),
    ].find((b) => b.textContent === value)!;
    b.click();
    await pause();
  };
  const panelEnd = (side: string) => {
    const panel = document.querySelector<HTMLElement>(`.${side}-side`)!;
    const content = panel.querySelector<HTMLElement>(".mapping-panel-content")!;
    const footer = panel.querySelector<HTMLElement>(".panel-capture-action")!;
    const button = footer.querySelector<HTMLButtonElement>("button")!;
    const p = panel.getBoundingClientRect(),
      f = footer.getBoundingClientRect();
    const b = button.getBoundingClientRect();
    return (
      panel.lastElementChild === footer &&
      getComputedStyle(footer).position === "static" &&
      f.top >= content.getBoundingClientRect().bottom - 2 &&
      Math.abs(f.bottom - p.bottom) <= 3 &&
      b.height > 0 &&
      b.top >= f.top &&
      b.bottom <= f.bottom &&
      !button.disabled &&
      [panel, ...panel.querySelectorAll<HTMLElement>("*")]
        .filter((e) => e.getClientRects().length > 0)
        .every(
          (e) =>
            !/^(auto|scroll|overlay)$/.test(getComputedStyle(e).overflowY) &&
            e.scrollTop === 0,
        )
    );
  };
  for (const [name, id] of [
    ["全部", "Cross"],
    ["按键", "Cross"],
    ["摇杆", "LS"],
    ["扳机", "R2"],
  ]) {
    await tab("输入类别", name);
    check("23输入分页面板末尾识别 " + name, panelEnd("input"));
    const list = [
      ...document.querySelectorAll<HTMLElement>(".input-side [data-entity]"),
    ];
    check(
      "23输入画布列表数量 " + name,
      list.length ===
        document.querySelectorAll(
          ".input-side .art-control,.input-side .back-controls button",
        ).length,
    );
    check(
      "23输入类型标签 " + name,
      list.every((b) => !!b.querySelector("small")?.textContent),
    );
    await click("识别实体输入");
    await click(
      id === "Cross"
        ? "模拟 Cross 按下"
        : id === "LS"
          ? "模拟摇杆越过 35%"
          : "模拟扳机越过 35%",
    );
    await click("确认选择");
    check(
      "23识别跨类别确认 " + name,
      document
        .querySelector(`.input-side [data-entity="${id}"]`)
        ?.getAttribute("aria-pressed") === "true",
    );
  }
  await tab("输入类别", "全部");
  const item = document.querySelector<HTMLElement>(
    '.input-side [data-entity="LS"]',
  )!;
  item.click();
  await pause();
  check(
    "23列表选摇杆同步画布",
    document
      .querySelector('.input-side [aria-label="左摇杆"]')
      ?.getAttribute("aria-pressed") === "true",
  );
  await hotspot("× / 南侧按键");
  check(
    "23画布选按钮同步列表",
    document
      .querySelector('.input-side [data-entity="Cross"]')
      ?.getAttribute("aria-pressed") === "true",
  );
  await tab("输入类别", "扳机");
  check(
    "23过滤不删除当前选择",
    !document.querySelector('.input-side [data-entity="Cross"]') &&
      document.querySelector(".input-side")!.textContent!.includes("已保留"),
  );
  await tab("输入类别", "全部");
  await capture("ux23-input-list");
  await click("输出优先");
  check("23输入摘要面板末尾识别", panelEnd("input"));
  check(
    "23摘要显示分页",
    document
      .querySelector('[data-summary="input"]')!
      .textContent!.includes("当前分页"),
  );
  for (const name of ["虚拟手柄", "键盘", "鼠标"]) {
    await click(name);
    check("23输出类型面板末尾录入 " + name, panelEnd("output"));
    await click("录入映射目标");
    const a = document.querySelector<HTMLElement>(".capture-area")!;
    a.dispatchEvent(
      new KeyboardEvent("keydown", { key: "k", code: "KeyK", bubbles: true }),
    );
    await pause();
    check(
      "23任何目标页监听键盘 " + name,
      document.querySelector("[role=dialog]")!.textContent!.includes("key:K"),
    );
    a.dispatchEvent(
      new PointerEvent("pointerdown", { button: 2, bubbles: true }),
    );
    await pause();
    check(
      "23任何目标页监听鼠标 " + name,
      document
        .querySelector("[role=dialog]")!
        .textContent!.includes("mouse:right"),
    );
    await click("取消识别");
    check(
      "23目标列表存在 " + name,
      document.querySelectorAll(".output-side [data-entity]").length > 0,
    );
  }
  await click("虚拟手柄");
  for (const name of ["全部", "按键", "摇杆", "扳机"]) {
    await tab("输出类别", name);
    check("23输出类别面板末尾录入 " + name, panelEnd("output"));
    check(
      "23输出列表画布数量 " + name,
      document.querySelectorAll(".output-side [data-entity]").length ===
        document.querySelectorAll(".output-side .art-control").length,
    );
    await click("录入映射目标");
    check(
      "23手柄候选不受筛选限制 " + name,
      !![...document.querySelectorAll("button")].find((b) =>
        b.textContent?.startsWith("模拟目标"),
      ),
    );
    await click("取消识别");
  }
  await tab("输出类别", "全部");
  let b = document.querySelector<HTMLElement>(
    '.output-side [data-entity="pad:south"]',
  )!;
  b.click();
  await pause();
  check(
    "23输出列表同步画布",
    document
      .querySelector(".output-side .art-control[aria-pressed=true]")
      ?.getAttribute("aria-label")
      ?.startsWith("输出 ") === true,
  );
  await capture("ux23-output-pad");
  await click("录入映射目标");
  const simulate = [...document.querySelectorAll<HTMLElement>("button")].find(
    (b) => b.textContent?.startsWith("模拟目标"),
  )!;
  simulate.click();
  await pause();
  await capture("ux23-capture");
  await click("确认选择");
  check(
    "23录入确认选择目标",
    document.querySelector(".target-selection")!.textContent!.includes("pad:"),
  );
  await click("键盘");
  document
    .querySelector<HTMLElement>('.output-side [data-entity="key:Space"]')!
    .click();
  await pause();
  check(
    "23键盘列表画布同步",
    document
      .querySelector('[aria-label="键盘 Space"]')
      ?.getAttribute("aria-pressed") === "true",
  );
  const main = document.getElementById("main-content")!;
  const selected = document.querySelector<HTMLElement>(
    '.output-side [data-entity="key:Space"]',
  )!;
  main.scrollTop = 0;
  await pause();
  const selectedTop = selected.getBoundingClientRect().top;
  main.scrollTop = 200;
  await pause();
  check(
    "23选中项随页面滚动且保留选择",
    main.scrollTop > 0 &&
      Math.abs(
        selectedTop - selected.getBoundingClientRect().top - main.scrollTop,
      ) < 3 &&
      selected.getAttribute("aria-pressed") === "true" &&
      document.querySelector<HTMLElement>(".output-side .entity-list")!
        .scrollTop === 0,
  );
  await capture("ux23-output-keyboard");
  await click("鼠标");
  document
    .querySelector<HTMLElement>('.output-side [data-entity="mouse:right"]')!
    .click();
  await pause();
  check(
    "23鼠标列表画布同步",
    document
      .querySelector('.output-side [aria-label="右键"]')
      ?.getAttribute("aria-pressed") === "true",
  );
  await capture("ux23-output-mouse");
  await click("输入优先");
  check("23折叠输出录入仍可用", panelEnd("output"));
  await click("录入映射目标");
  check("23折叠输出打开录入", !!document.querySelector("[role=dialog]"));
  await click("取消识别");
  await capture("ux23-summary");
  // Exercise the browser-reader seam with controlled standard Gamepad snapshots, not hardware evidence.
  const descriptor = Object.getOwnPropertyDescriptor(navigator, "getGamepads");
  const buttons = Array.from({ length: 17 }, () => ({
    pressed: false,
    touched: false,
    value: 0,
  }));
  const axes = [0, 0, 0, 0];
  const pad = {
    id: "controlled-standard",
    index: 0,
    mapping: "standard",
    connected: true,
    buttons,
    axes,
  };
  try {
    Object.defineProperty(navigator, "getGamepads", {
      configurable: true,
      value: () => [pad],
    });
    buttons[0] = { pressed: true, touched: true, value: 1 };
    await click("识别实体输入");
    await pause();
    check(
      "23标准手柄已持有基线不误录",
      [...document.querySelectorAll<HTMLButtonElement>("button")].find(
        (b) => b.textContent === "确认选择",
      )!.disabled,
    );
    buttons[0] = { pressed: false, touched: false, value: 0 };
    await pause();
    buttons[0] = { pressed: true, touched: true, value: 1 };
    await pause();
    check(
      "23标准手柄新边沿映射实体Cross",
      document
        .querySelector("[role=dialog]")!
        .textContent!.includes("候选：× / 南侧按键"),
    );
    await click("取消识别");
    await click("录入映射目标");
    await pause();
    axes[0] = 0.8;
    await pause();
    check(
      "23标准手柄轴录入逻辑目标",
      document
        .querySelector("[role=dialog]")!
        .textContent!.includes("pad:left-stick"),
    );
    await click("取消识别");
    check("23取消监听保留原目标", !document.querySelector("[role=dialog]"));
  } finally {
    if (descriptor) Object.defineProperty(navigator, "getGamepads", descriptor);
    else delete (navigator as any).getGamepads;
  }
  await request("test.viewport", { width: 760, height: 900, scale: 1 });
  await click("输出优先");
  check(
    "23窄窗口列表无横向溢出",
    document.documentElement.scrollWidth <= innerWidth + 1,
  );
  await capture("ux23-narrow");
  await request("test.viewport", { width: 1280, height: 820, scale: 1 });
  await route("home");
  await capture("ux23-home");
}
