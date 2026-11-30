import { call, request } from "../bridge";
import { initial, parseDraft, validate } from "./model";
import { resolveDevice } from "./state";
import { conversionRows, mappingSupport } from "./capabilities";
const sleep = (ms = 260) => new Promise((r) => setTimeout(r, ms));
const checks: { name: string; pass: boolean; detail?: unknown }[] = [];
function check(name: string, pass: boolean, detail?: unknown) {
  checks.push({ name, pass, detail });
  if (!pass) throw Error(name);
}
function button(text: string) {
  const el = [
    ...document.querySelectorAll<HTMLElement>(
      "button,[role=radio],[role=button]",
    ),
  ].find(
    (x) =>
      x.textContent?.trim() === text ||
      x.getAttribute("aria-label") === text ||
      x.getAttribute("aria-label") === "键盘 " + text,
  );
  if (!el) throw Error("Button missing: " + text);
  return el;
}
async function reveal(el: Element) {
  const panel = el.closest<HTMLElement>(".expanded-panel[hidden]");
  if (panel) {
    document
      .querySelector<HTMLButtonElement>(
        `[data-summary="${panel.dataset.panel}"] button`,
      )!
      .click();
    await sleep();
  }
}
async function click(text: string) {
  await reveal(button(text));
  button(text).dispatchEvent(new MouseEvent("click", { bubbles: true }));
  await sleep();
}
async function route(page: string) {
  location.hash = page;
  await sleep(160);
}
function input(label: string, value: string) {
  const el = document.querySelector<HTMLInputElement>(
    `input[aria-label="${label}"],input#${label}`,
  );
  if (!el) throw Error("Missing input " + label);
  Object.getOwnPropertyDescriptor(
    HTMLInputElement.prototype,
    "value",
  )!.set!.call(el, value);
  el.dispatchEvent(new Event("input", { bubbles: true }));
}
async function select(label: string, option: string) {
  const el = [
    ...document.querySelectorAll<HTMLElement>("[role=combobox]"),
  ].find(
    (e) =>
      e.id &&
      document.querySelector(`label[for="${e.id}"]`)?.textContent === label,
  );
  if (!el) throw Error("Select missing " + label);
  await reveal(el);
  el.dispatchEvent(
    new PointerEvent("pointerdown", {
      bubbles: true,
      button: 0,
      pointerType: "mouse",
      ctrlKey: false,
    }),
  );
  await sleep();
  const o = [...document.querySelectorAll<HTMLElement>("[role=option]")].find(
    (x) => x.textContent === option,
  );
  if (!o) throw Error("Option missing " + option);
  o.click();
  await sleep();
}
async function captureContext(name: string) {
  const panel = document.querySelector<HTMLElement>("#main-content")!,
    section = panel.querySelector<HTMLElement>(
      ".output-side .output-parameters",
    )!;
  panel.scrollTop +=
    section.getBoundingClientRect().top -
    panel.getBoundingClientRect().top -
    18;
  await capture(name);
  panel.scrollTop = 0;
  await sleep();
}
async function capture(name: string) {
  document.querySelector<HTMLElement>('[aria-label="关闭提示"]')?.click();
  await sleep(280);
  await request("test.capture", { name });
}
function overflow() {
  const main = document.querySelector("main")!;
  return (
    document.documentElement.scrollWidth > innerWidth + 1 ||
    main.scrollWidth > main.clientWidth + 2
  );
}
function contrast(a: string, b: string) {
  const style = getComputedStyle(document.documentElement);
  const lum = (key: string) => {
    let h = style.getPropertyValue("--" + key).trim();
    if (h.length === 4) h = "#" + [...h.slice(1)].map((c) => c + c).join("");
    const vals = [1, 3, 5]
      .map((i) => parseInt(h.slice(i, i + 2), 16) / 255)
      .map((v) =>
        v <= 0.04045 ? v / 12.92 : Math.pow((v + 0.055) / 1.055, 2.4),
      );
    return vals[0] * 0.2126 + vals[1] * 0.7152 + vals[2] * 0.0722;
  };
  const x = lum(a),
    y = lum(b);
  return (Math.max(x, y) + 0.05) / (Math.min(x, y) + 0.05);
}
const snapshot = () =>
  JSON.parse(localStorage.getItem("mapper.product-ux.2.1")!);
async function hotspot(label: string) {
  const e = document.querySelector<HTMLElement>(
    `[role=button][aria-label="${label}"]`,
  );
  if (!e) throw Error("Missing hotspot " + label);
  await reveal(e);
  e.dispatchEvent(new MouseEvent("click", { bubbles: true }));
  await sleep();
}
async function nativeSelect(id: string, value: string) {
  const e = document.getElementById(id) as HTMLSelectElement;
  e.value = value;
  e.dispatchEvent(new Event("change", { bubbles: true }));
  await sleep();
}
async function save() {
  await click("保存示例");
}
// Keep diagnostics below the existing host envelope limit; do not relax it.
async function report(suite: string) {
  const batches: typeof checks[] = [];
  let batch: typeof checks = [];
  for (const item of checks) {
    if (JSON.stringify({ checks: [...batch, item] }).length > 10000) {
      batches.push(batch);
      batch = [];
    }
    batch.push(item);
  }
  if (batch.length) batches.push(batch);
  for (const [part, items] of batches.entries()) {
    await request("test.complete", {
      suite, part: part + 1, parts: batches.length, total: checks.length, checks: items,
    });
  }
}
async function run() {
  await sleep(600);
  await click("设备线稿");
  await call("ui.ready");
  check("真实App只读", (await call("app.status")).hardwareAccess === false);
  check("默认工作台", location.hash === "#home");
  check("A风格无AB切换", !document.querySelector('[aria-label="视觉方向"]'));
  check("单设备自动选择", resolveDevice(["dse"], "xbox") === "dse");
  check("多设备恢复历史", resolveDevice(["dse", "xbox"], "xbox") === "xbox");
  check("多设备未知不乱选", resolveDevice(["dse", "xbox"], null) === null);
  check("断开不继承旧设备", resolveDevice([], "dse") === null);
  check("默认配置有效", validate(initial).length === 0);
  check(
    "兼容旧原型",
    parseDraft(JSON.stringify({ schema: "mapper-ux-demo/1", draft: initial }))
      .routes.simple === "mouse:move",
  );
  if (sessionStorage.getItem("review21-reload")) {
    const d = snapshot().draft;
    check(
      "重载保留双击Space",
      d.buttons.Cross.some(
        (b: { type: string; target: string }) =>
          b.type === "double" && b.target === "key:Space",
      ),
    );
    check("恢复转换后Profile", d.output === "Switch Pro");
    check("恢复触摸映射", d.routes.touch["双指轻点"] === "mouse:right");
    check(
      "重载保留摇杆曲线",
      d.buttons.LS.some(
        (b: any) =>
          b.stickOutput?.inner === 12 && b.stickOutput?.points[1].y === 0.4,
      ),
    );
    check(
      "重载保留Flick关系",
      d.buttons.LS.some(
        (b: any) => b.target === "mouse:flick" && b.stickOutput,
      ),
    );
    check(
      "重载保留扳机区间",
      d.buttons.R2.some(
        (b: any) =>
          b.triggerOutput?.start === 15 && b.triggerOutput?.end === 90,
      ),
    );
    await report("reload21");
    await request("test.close");
    return;
  }
  await capture("workbench21");
  await route("mapping");
  const beforeOutputChoice=JSON.stringify(snapshot().draft.buttons);
  await hotspot("输出 A");
  check("反向选择不自动创建",JSON.stringify(snapshot().draft.buttons)===beforeOutputChoice);
  check(
    "反向关联可见",
    document.querySelector(".reverse-links")!.textContent!.includes("普通按压"),
  );
  await hotspot("× / 南侧按键");
  await click("建立映射");
  await save();
  check(
    "Cross建立A",
    snapshot().draft.buttons.Cross.filter(
      (b: { target: string }) => b.target === "pad:south",
    ).length === 2,
  );
  // Multiple behaviors with stable independent IDs.
  await click("新增另一条映射");
  await hotspot("输出 B");
  await select("触发行为", "长按");
  input("长按阈值", "250");
  await sleep();
  await click("建立映射");
  await save();
  check(
    "独立长按250",
    snapshot().draft.buttons.Cross.some(
      (b: { type: string; ms: number }) => b.type === "hold" && b.ms === 250,
    ),
  );
  await click("新增另一条映射");
  await click("键盘");
  await click("Space");
  await select("触发行为", "双击");
  await click("建立映射");
  await save();
  check(
    "双击Space",
    snapshot().draft.buttons.Cross.some(
      (b: { type: string; target: string }) =>
        b.type === "double" && b.target === "key:Space",
    ),
  );
  await capture("keyboard21");
  await click("输入优先");
  check(
    "聚焦输入不丢选中",
    document
      .querySelector('.input-side [aria-label="× / 南侧按键"]')
      ?.getAttribute("aria-pressed") === "true",
  );
  await click("输出优先");
  check(
    "聚焦输出保留行为",
    !!document
      .querySelector(".behavior-context")!
      .textContent!.includes("更新此映射"),
  );
  const separator = document.querySelector<HTMLElement>(
    "[data-slot=resizable-handle]",
  )!;
  separator.focus();
  separator.dispatchEvent(
    new KeyboardEvent("keydown", { key: "ArrowLeft", bubbles: true }),
  );
  await sleep();
  check("分隔线键盘可聚焦", document.activeElement === separator);
  await click("鼠标");
  await click("连续移动 XY");
  check("数字到连续移动被阻止", button("更新此映射").hasAttribute("disabled"));
  await capture("mouse21");
  await click("左键");
  await click("更新此映射");
  await save();
  // Restore double target for reload evidence using existing stable binding.
  await click("键盘");
  await click("Space");
  await click("更新此映射");
  await save();
  await click("录入映射目标");
  const captureArea = document.querySelector<HTMLElement>(".capture-area")!;
  captureArea.dispatchEvent(
    new KeyboardEvent("keydown", {
      key: "k",
      code: "KeyK",
      ctrlKey: true,
      bubbles: true,
    }),
  );
  await sleep();
  check(
    "本地组合键捕获",
    document
      .querySelector("[role=dialog]")!
      .textContent!.includes("key:Control+K"),
  );
  await click("取消识别");
  check(
    "取消保留Space",
    document.querySelector(".target-selection")!.textContent!.includes("Space"),
  );
  await click("录入映射目标");
  document
    .querySelector<HTMLElement>(".capture-area")!
    .dispatchEvent(
      new KeyboardEvent("keydown", { key: "Escape", bubbles: true }),
    );
  await sleep();
  check("Escape取消录入", !document.querySelector("[role=dialog]"));
  await click("鼠标");
  await click("录入映射目标");
  document
    .querySelector<HTMLElement>(".capture-area")!
    .dispatchEvent(
      new PointerEvent("pointerdown", { button: 2, bubbles: true }),
    );
  await sleep();
  check(
    "本地鼠标录入",
    document
      .querySelector("[role=dialog]")!
      .textContent!.includes("mouse:right"),
  );
  await click("取消识别");
  await click("识别实体输入");
  await sleep(10200);
  check(
    "录入超时不确认",
    button("确认选择").hasAttribute("disabled") &&
      document.querySelector("[role=dialog]")!.textContent!.includes("已超时"),
  );
  await click("取消识别");
  const touchConversion = structuredClone(initial);
  touchConversion.routes.touch["双指轻点"] = "pad:touch";
  touchConversion.output = "DualShock 4";
  check(
    "转换检查触摸目标",
    conversionRows(touchConversion, "Xbox One", "物理位置").some(
      (r) => r.id === "touch:双指轻点" && !r.to,
    ),
  );
  await click("识别实体输入");
  await click("模拟 2% 漂移（忽略）");
  check("噪声不确认", button("确认选择").hasAttribute("disabled"));
  await click("模拟摇杆越过 35%");
  await click("确认选择");
  check(
    "模拟确认选择摇杆",
    document
      .querySelector('.input-side [aria-label="左摇杆"]')!
      .getAttribute("aria-pressed") === "true",
  );
  await click("虚拟手柄");
  await hotspot("输出 左摇杆 XY");
  await click("建立映射");
  await save();
  check(
    "轴到轴示例",
    snapshot().draft.buttons.LS.some(
      (b: { target: string }) => b.target === "pad:left-stick",
    ),
  );
  await hotspot("右扳机");
  await hotspot("输出 RT");
  await click("建立映射");
  await save();
  await capture("mapping21");
  // Refinement: each relation owns its output parameters; the input canvas never hosts editors.
  await hotspot("× / 南侧按键");
  await hotspot("输出 A");
  await click("输入优先");
  await capture("refine-input-focus");
  check("输入视觉聚焦", !!document.querySelector(".input-side.is-focused"));
  await click("输出优先");
  await capture("refine-button");
  check("输出视觉聚焦", !!document.querySelector(".output-side.is-focused"));
  check(
    "输入区没有摇杆参数",
    !document.querySelector(".input-side .stick-output-editor"),
  );
  await hotspot("左摇杆");
  await hotspot("输出 左摇杆 XY");
  check(
    "摇杆目标展示参数",
    !!document.querySelector(".output-side .stick-output-editor"),
  );
  input("内死区", "12");
  await sleep();
  input("外死区边界", "96");
  await sleep();
  await click("添加节点");
  check("曲线添加正常", document.querySelectorAll(".point-row").length === 5);
  await click("删除节点2");
  check("曲线删除正常", document.querySelectorAll(".point-row").length === 4);
  await click("线性");
  check("曲线重置正常", document.querySelectorAll(".point-row").length === 3);
  input("节点2输出", "0.4");
  await sleep();
  await click("建立映射");
  await save();
  check(
    "摇杆参数挂到绑定",
    snapshot().draft.buttons.LS.some(
      (b: any) =>
        b.stickOutput?.inner === 12 && b.stickOutput?.points[1].y === 0.4,
    ),
  );
  check("未改共享旧参数", snapshot().draft.stick.inner === 8);
  await captureContext("refine-stick");
  await click("新增另一条映射");
  await click("鼠标");
  check("切换类型清除参数区", !document.querySelector(".stick-output-editor"));
  await click("Flick 转向");
  check(
    "Flick仅作为输出能力",
    !!document.querySelector(".output-parameters") &&
      !document.querySelector(".curve-wrap"),
  );
  await click("建立映射");
  await save();
  check(
    "Flick关系独立保存",
    snapshot().draft.buttons.LS.some(
      (b: any) => b.target === "mouse:flick" && b.stickOutput,
    ),
  );
  await captureContext("refine-flick");
  await hotspot("右摇杆");
  await click("虚拟手柄");
  await hotspot("输出 右摇杆 XY");
  check(
    "另一来源不继承参数",
    (document.querySelector('input[aria-label="内死区"]') as HTMLInputElement)
      .value === "8",
  );
  await hotspot("× / 南侧按键");
  check(
    "按钮输入清除摇杆参数",
    !document.querySelector(".stick-output-editor"),
  );
  await click("鼠标");
  check(
    "按钮无Flick能力",
    ![...document.querySelectorAll("button")].some(
      (b) => b.textContent === "Flick 转向",
    ),
  );
  await click("左键");
  await capture("refine-mouse");
  await click("键盘");
  await click("Space");
  await capture("refine-keyboard");
  await hotspot("右扳机");
  await click("虚拟手柄");
  await hotspot("输出 RT");
  check(
    "扳机展示独立参数",
    !!document.querySelector('[data-kind="trigger"]') &&
      !document.querySelector(".stick-output-editor"),
  );
  input("触发起点", "15");
  await sleep();
  input("完全触发位置", "90");
  await sleep();
  await click("建立映射");
  await save();
  check(
    "扳机参数挂到关系",
    snapshot().draft.buttons.R2.some(
      (b: any) => b.triggerOutput?.start === 15 && b.triggerOutput?.end === 90,
    ),
  );
  await captureContext("refine-trigger");
  await hotspot("输出 A");
  check(
    "扳机数字区间显式",
    document
      .querySelector(".parameter-caption")
      ?.textContent?.includes("区间数字触发") === true,
  );
  await captureContext("refine-trigger-digital");
  const invalid = structuredClone(initial);
  invalid.buttons.Cross[0].stickOutput = {
    inner: 90,
    outer: 50,
    points: [
      { x: 0, y: 0 },
      { x: 1, y: 1 },
    ],
  };
  check("拒绝非法映射参数", validate(invalid).length > 0);
  await route("home");
  await capture("refine-workbench");
  await route("mapping");
  const before = JSON.stringify(snapshot().draft);
  await route("settings");
  await click("多个设备 · 无历史");
  await route("home");
  check(
    "多设备要求选择",
    (document.querySelector("#device-select") as HTMLSelectElement).value ===
      "",
  );
  await nativeSelect("device-select", "xbox");
  await save();
  check(
    "设备切换保留映射",
    JSON.stringify(snapshot().draft.buttons) ===
      JSON.stringify(JSON.parse(before).buttons),
  );
  await route("settings");
  await click("没有设备");
  await route("profiles");
  check("离线配置可编辑", !!document.querySelector("#profile-name"));
  await capture("offline21");
  await route("settings");
  await click("单个 DSE");
  await route("home");
  await select("虚拟输出目标", "DualShock 4");
  check(
    "转换位置标明",
    document.querySelector("[role=dialog]")!.textContent!.includes("物理位置"),
  );
  await capture("conversion-ds4");
  await click("取消转换");
  await save();
  check("取消目标不变", snapshot().draft.output === "Xbox One");
  await select("虚拟输出目标", "DualShock 4");
  await select("面键转换原则", "功能语义");
  check("功能语义阻止猜测", button("生成适配副本").hasAttribute("disabled"));
  await select("面键转换原则", "物理位置");
  await click("生成适配副本");
  await save();
  check(
    "DS4转换生成副本",
    snapshot().draft.output === "DualShock 4" &&
      snapshot().library.some(
        (p: { draft: { output: string } }) => p.draft.output === "Xbox One",
      ),
  );
  await select("虚拟输出目标", "Switch Pro");
  check(
    "模拟扳机损失提示",
    document.querySelector("[role=dialog]")!.textContent!.includes("有损转换"),
  );
  check("未确认不能丢行程", button("生成适配副本").hasAttribute("disabled"));
  await capture("conversion-lossy");
  document
    .querySelector<HTMLElement>('[aria-label="接受模拟行程损失"]')!
    .click();
  await sleep();
  await click("生成适配副本");
  await save();
  check(
    "阈值写入副本",
    snapshot().draft.buttons.R2[0].conversion.threshold === 50,
  );
  check(
    "位置B到Circle定义",
    conversionRows(initial, "DualShock 4", "物理位置").find(
      (r) => r.id === "cross-hold",
    )?.after === "○",
  );
  check(
    "Switch标签交换位置",
    conversionRows(initial, "Switch Pro", "按键标签").find(
      (r) => r.id === "cross-regular",
    )?.to === "pad:east",
  );
  check(
    "类型规则不无条件成功",
    mappingSupport("Cross", "pad:right-stick", "Xbox One").level === "blocked",
  );
  await route("touch");
  await select("触摸手势", "双指轻点");
  await click("鼠标");
  await click("右键");
  await click("保存触摸映射");
  await save();
  check(
    "触摸页共享Profile",
    snapshot().draft.routes.touch["双指轻点"] === "mouse:right",
  );
  await capture("touch21");
  await route("gyro");
  await click("鼠标");
  await click("连续移动 XY");
  await click("保存此模块映射");
  await save();
  check(
    "Quaternion输出映射",
    snapshot().draft.routes.quaternion === "mouse:move",
  );
  await click("Simple Gyro");
  await click("虚拟手柄");
  await hotspot("输出 右摇杆 XY");
  await click("保存此模块映射");
  await save();
  check(
    "Simple独立输出",
    snapshot().draft.routes.simple === "pad:right-stick" &&
      snapshot().draft.routes.quaternion === "mouse:move",
  );
  await capture("gyro21");
  await route("profiles");
  await click("导出文本");
  check(
    "导出新格式",
    document
      .querySelector<HTMLTextAreaElement>("textarea")!
      .value.includes("mapper-ux-demo/2.1"),
  );
  await click("完成");
  await click("导入文本");
  const ta = document.querySelector<HTMLTextAreaElement>("textarea")!;
  Object.getOwnPropertyDescriptor(
    HTMLTextAreaElement.prototype,
    "value",
  )!.set!.call(ta, "{}");
  ta.dispatchEvent(new Event("input", { bubbles: true }));
  await sleep();
  await click("校验并导入");
  check("拒绝非法导入", !!document.querySelector("[role=alert]"));
  await click("取消");
  await (
    await import("./review22-test")
  ).review22({ click, hotspot, route, capture, check, request });
  await (
    await import("./review23-test")
  ).review23({ click, hotspot, route, capture, check, request });
  await (
    await import("./review24-test")
  ).review24({ click, hotspot, route, capture, check, request });
  await (await import("./review25-test")).review25({click,hotspot,route,capture,check,request,select});
  await (await import("./review-controls-test")).reviewControls({click,hotspot,route,capture,check,request});
  for (const scale of [1, 1.5, 2]) {
    await request("test.viewport", { width: 1100, height: 760, scale });
    for (const p of ["home", "mapping", "gyro", "touch", "profiles"]) {
      await route(p);
      check(`布局 ${p} ${scale}x`, !overflow());
    }
    await capture("layout-" + String(scale).replace(".", "-"));
  }
  for (const [width, height] of [
    [760, 600],
    [1000, 760],
    [1280, 860],
  ]) {
    const r = await request("test.window", { width, height });
    await route("mapping");
    check("实际窗口" + width, !overflow(), r);
    await capture("native21-" + width);
  }
  await route("home");
  await save();
  await report("ux21");
  sessionStorage.setItem("review21-reload", "1");
  location.reload();
}
run().catch(async (e) => {
  checks.push({ name: String(e), pass: false });
  await report("failed");
  await request("test.close");
});
