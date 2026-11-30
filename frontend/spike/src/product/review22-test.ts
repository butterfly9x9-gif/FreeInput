import { keyboardLayout } from "./KeyboardArt";
type Helpers = {
  click: (s: string) => Promise<void>;
  hotspot: (s: string) => Promise<void>;
  route: (s: string) => Promise<void>;
  capture: (s: string) => Promise<void>;
  check: (s: string, p: boolean, d?: unknown) => void;
  request: (s: string, p: any) => Promise<any>;
};
const pause = () => new Promise((r) => setTimeout(r, 280));
export async function review22(h: Helpers) {
  const { click, hotspot, route, capture, check, request } = h;
  await route("home");
  await capture("ux22-workbench");
  await route("mapping");
  await click("输入优先");
  check(
    "22输入聚焦实际折叠输出",
    !!document.querySelector('[data-summary="output"]') &&
      !!document.querySelector('[data-panel="output"][hidden]'),
  );
  const width = () =>
    document.querySelector(".input-side")!.getBoundingClientRect().width /
    (document.querySelector(".input-side")!.getBoundingClientRect().width +
      document.querySelector(".output-side")!.getBoundingClientRect().width);
  check("22输入主区约七成", width() > 0.65 && width() < 0.75);
  await capture("ux22-input-focus");
  const inputLabels = [
    ...document.querySelectorAll<HTMLElement>(
      '.input-side .art-control,[aria-label="背面辅助控件"] button',
    ),
  ].map((e) => e.getAttribute("aria-label")!);
  for (const label of inputLabels) {
    await click(label);
    check(
      "22实体热点 " + label,
      document
        .querySelector(`.input-side [aria-label="${label}"]`)
        ?.getAttribute("aria-pressed") === "true",
    );
  }
  await hotspot("× / 南侧按键");
  await click("展开并编辑输出 →");
  check(
    "22输出聚焦实际折叠输入",
    !!document.querySelector('[data-summary="input"]') &&
      !!document.querySelector('[data-panel="input"][hidden]'),
  );
  check("22输出主区约七成", width() > 0.25 && width() < 0.35);
  await click("虚拟手柄");
  const padLabels = [
    ...document.querySelectorAll<HTMLElement>(".output-side .art-control"),
  ].map((e) => e.getAttribute("aria-label")!);
  for (const label of padLabels) {
    await hotspot(label);
    check(
      "22输出热点 " + label,
      document
        .querySelector(`.output-side [aria-label="${label}"]`)
        ?.getAttribute("aria-pressed") === "true",
    );
  }
  await hotspot(
    "输出 " +
      (document.querySelector('.output-side [aria-label="输出 B"]')
        ? "B"
        : "A"),
  );
  await capture("ux22-output-focus");
  await click("键盘");
  for (const key of [
    "F1",
    "Space",
    "Shift",
    "Control",
    "Enter",
    "ArrowLeft",
    "Numpad1",
  ]) {
    await click("键盘 " + key);
    check(
      "22键盘目标 " + key,
      document
        .querySelector(".target-selection")!
        .textContent!.includes("key:" + key),
    );
  }
  check(
    "22完整ANSI物理布局",
    keyboardLayout.find((k) => k.id === "Shift")!.y >
      keyboardLayout.find((k) => k.id === "A")!.y &&
      keyboardLayout.find((k) => k.id === "F1")!.y <
        keyboardLayout.find((k) => k.id === "1")!.y,
  );
  await capture("ux22-keyboard");
  await click("收起数字区");
  check(
    "22键盘紧凑不残留数字区",
    !document.querySelector('[aria-label="键盘 Numpad1"]'),
  );
  await click("展开数字区");
  await click("鼠标");
  for (const name of [
    "左键",
    "右键",
    "中键",
    "侧键 1",
    "侧键 2",
    "滚轮向上",
    "滚轮向下",
  ]) {
    await click(name);
    check(
      "22鼠标目标 " + name,
      !document
        .querySelector(".target-selection")!
        .textContent!.includes("待指定"),
    );
  }
  await click("左键");
  await capture("ux22-mouse");
  await click("展开并编辑输入 →");
  await hotspot("左摇杆");
  await click("展开并编辑输出 →");
  await click("鼠标");
  await click("Flick 转向");
  check("22输出Flick展开", !!document.querySelector(".output-parameters"));
  await click("展开并编辑输入 →");
  await hotspot("右扳机");
  await click("展开并编辑输出 →");
  await click("虚拟手柄");
  await hotspot(
    "输出 " +
      (document.querySelector('[aria-label="输出 RT"]')
        ? "RT"
        : document.querySelector('[aria-label="输出 ZR"]')
          ? "ZR"
          : "R2"),
  );
  check(
    "22摘要切换输入清除旧Flick曲线",
    !document.querySelector(".stick-output-editor") &&
      !!document.querySelector('[data-kind="trigger"]'),
  );
  const main = document.getElementById("main-content")!;
  main.scrollTop = 280;
  await pause();
  const before = main.scrollTop;
  const targetBefore = document.querySelector(".target-selection")!.textContent;
  await click("输入优先");
  await click("输出优先");
  check(
    "22页面滚动后切换保留输出选择",
    before > 0 &&
      document.querySelector(".target-selection")!.textContent ===
        targetBefore &&
      !!document.querySelector('[data-kind="trigger"]'),
  );
  for (let i = 0; i < 8; i++) {
    const label = i % 2 ? "输出优先" : "输入优先";
    [...document.querySelectorAll<HTMLElement>("[role=radio]")]
      .find((e) => e.textContent === label)!
      .click();
    await new Promise((r) => setTimeout(r, 25));
  }
  await pause();
  check(
    "22快速切换落在最后状态",
    !!document.querySelector('[data-summary="input"]') &&
      !document.querySelector('[data-summary="output"]'),
  );
  await click("均衡");
  check("22均衡两侧展开", !document.querySelector(".expanded-panel[hidden]"));
  const divider = document.querySelector<HTMLElement>(
    "[data-slot=resizable-handle]",
  )!;
  divider.focus();
  divider.dispatchEvent(
    new KeyboardEvent("keydown", { key: "ArrowRight", bubbles: true }),
  );
  await pause();
  const manualWidth = width();
  await hotspot("× / 南侧按键");
  check(
    "22手动比例不被点击抢回",
    document.querySelector(".focus-workspace")?.getAttribute("data-manual") ===
      "true" && Math.abs(width() - manualWidth) < 0.01,
  );
  await click("输出优先");
  check(
    "22明确聚焦退出手动模式",
    document.querySelector(".focus-workspace")?.getAttribute("data-manual") ===
      "false",
  );
  await capture("ux22-summary");
  for (const [w, ht] of [
    [1280, 720],
    [1600, 900],
    [1920, 1080],
  ])
    for (const scale of [1, 1.5]) {
      await request("test.viewport", { width: w, height: ht, scale });
      await click("均衡");
      check(
        `22布局 ${w}x${ht} @${scale}`,
        document.documentElement.scrollWidth <= innerWidth + 1,
      );
      await capture(`ux22-${w}-${String(scale).replace(".", "-")}`);
    }
  await request("test.viewport", { width: 1280, height: 720, scale: 2 });
  await click("输入优先");
  check(
    "22两倍缩放布局",
    document.documentElement.scrollWidth <= innerWidth + 1,
  );
  await capture("ux22-200dpi");
  await request("test.viewport", { width: 760, height: 720, scale: 1 });
  await click("输出优先");
  check(
    "22窄窗口摘要无横向溢出",
    !!document.querySelector('[data-summary="input"]') &&
      document.documentElement.scrollWidth <= innerWidth + 1,
  );
  await capture("ux22-narrow");
  await request("test.viewport", { width: 1280, height: 820, scale: 1 });
  await route("home");
}
