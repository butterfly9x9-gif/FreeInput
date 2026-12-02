# 0.1 preview 2 — release review / 发布检查

Product version remains **0.1**. This is a public testing preview, not a claim that every controller, driver or game has been verified.

产品版本保持 **0.1**。本轮为公开测试更新，自动回归不代表所有手柄、驱动和游戏均已实测。

## Changes / 本轮变化

- Multi-sample IMU reports are processed in sample order for mouse, stick, raw IMU passthrough and virtual IMU. Output scheduling uses the sample timeline; UI polling does not set the hardware rate. Sub-count mouse motion retains its residual.
- Mouse mappings can use the existing injection backend or the virtual HID mouse backend. The choice applies to all mouse mappings, not just Switch input. Mouse-wheel actions support a configurable number of steps.
- HidHide's disabled global hiding state is explained before starting. Enabling it requires consent for the specific existing entries; unrelated applications' configuration is preserved.
- Selecting both mapping endpoints creates the relationship automatically. Collapsed relationship cards can change their endpoint directly. Touch targets and chord members use the same categorized selector as basic mappings.
- Chords support held, timed unordered and timed primary-first forms, with any/all member conditions. The portable Core evaluates them; the UI only edits configuration.
- Controller and mouse canvases adapt to panel size. Saved layout coordinates remain stable. Stick-click controls use stick centers, including button-only views.
- Card headings and mapping settings are more consistent. Calibration controls are inside the motion preview. Closing offers Exit, Minimize or Cancel, with a remembered choice that can be reset in Settings. Minimizing keeps the mapping session running.

对应更新：多样本陀螺仪按序处理与定时输出；通用虚拟 HID 鼠标与滚轮步数；HidHide 开启确认；自动建立映射、可直接切换的关系卡片与统一分类选择；三种组合形式及任一/全部条件；自适应控件画布与摇杆中心按键；统一标题、预览内校准以及关闭/最小化选项。

## Architecture / 架构核对

| Responsibility / 职责 | Owner / 所属模块 | Boundary / 边界 |
| --- | --- | --- |
| Protocol parsing, HID descriptors and raw sample timing / 协议、描述符、原始样本时间 | `src/input` (FreeHid) | No Core, UI, SDL runtime or Windows driver dependency / 不依赖映射核心、界面、SDL 运行库或 Windows 驱动 |
| Sample expansion, curves, gyro, chords and mapping lifecycle / 样本展开、曲线、陀螺仪、组合及映射生命周期 | Portable `src/core` | Same production implementation used by replay tests / 回放测试使用同一生产实现 |
| Ordered delivery and sample pacing / 有序交付与样本节奏 | `src/output` | Bounded queue, explicit cancellation and failure / 有界队列，取消与失败可观察 |
| HID encoding, precision wait, drivers and mouse backend / 报告编码、精细等待、驱动、鼠标后端 | `src/platform/windows` | Platform-specific implementation stays outside portable modules / 平台实现不进入可移植模块 |
| Profile editing and presentation / 配置编辑和显示 | Frontend | Does not calculate real mapping output / 不替代后端计算实际输出 |
| Window preferences, launch consent and session cleanup / 窗口偏好、启动确认、会话清理 | Desktop Host | Preferences stay outside profiles; normal cleanup is retained / 窗口偏好独立保存，退出保留既有清理路径 |

FreeHid and spatial aiming exports were built and tested outside the main source tree. This verifies independent use on the tested Windows toolchain, not hardware support on other operating systems.

FreeHid 与空间算法导出包均在主源码树之外构建、测试，确认可独立使用；不据此宣称其他系统已经完成硬件验证。

## Build corrections / 构建修正

- Refreshed the locked hash of the frontend lockfile after the product version changed to 0.1. Dependency versions and integrity entries did not change.
- Preserve the exact bytes of both hashed lockfiles in Git. Checkout line-ending conversion must not invalidate dependency verification on another computer.
- Added the chord-mode compiler integration test to the standard release build, so future packaging cannot omit this check.
- Isolated the real-time source-follow fixture from concurrent CPU-heavy CTest jobs. Its real 8 ms deadline and all assertions remain unchanged; the full build still runs it. A parallel run failed the displacement check, while the isolated repeat passed. This fixture is not evidence of sustained physical 8 kHz operation.
- Corrected the installer command example to use version 0.1.

修正版本调整后的锁文件摘要，禁止 Git 自动改变被校验锁文件的换行符，将组合模式编译检查纳入标准发布构建，并让使用真实 8ms 截止时间的测试独占 CTest 执行，避免与重负载回放争抢调度。没有放宽运行时截止时间，也没有删除测试断言。

## Verification / 验证结果

- Portable native tests: **59/59 Debug + 59/59 Release**. Windows tests: **69/69 Debug + 69/69 Release**; **256 total**, all passed on the final run.
- The fresh desktop build passed **156 layout checks + 258 mapping/UI checks**. These cover adaptive canvas bounds, centered stick clicks for all displayed output personas, chord forms, categorized selectors, touch behavior and close preferences.
- Standard release build completed compiler/service tests, **122 displayed output targets**, session consent/recovery, diagnostics, desktop dialogs, and production frontend checks.
- Standalone FreeHid: **2/2** tests. Standalone spatial aiming example: **1/1** test. Both exports built outside the main source tree.
- Runtime verification: **782 registered files**, **255 trusted component files**. Third-party notice collection: **124 frontend packages + 3 managed/runtime entries**, plus protocol, asset, SDK and installer notices.
- No physical-device mapping session, driver installation or HidHide mutation was performed for this release audit. Installer creation and integrity verification do not replace a new-machine installation test.

最终回归通过：原生 256 项、真实桌面宿主界面 414 项、独立 FreeHid 2 项、独立空间算法示例 1 项；标准构建中的配置编译、启动确认、恢复、诊断、对话框和前端检查也全部完成。运行包登记 782 个文件、255 个受信组件文件。此次检查没有操作真实映射会话、安装驱动或修改 HidHide；仍需测试人员验证新电脑安装和实机行为。

## Distribution / 分发边界

Public source is exported through an explicit allowlist. The installer contains production components and their licenses, without private profiles, layouts, captures, old UI prototypes or test pages. Existing user data is not replaced. The experimental game-angle calibration plugin remains paused and excluded.

公开源码按明确范围导出；安装包仅包含生产组件和许可，不包含个人配置、布局、实测、历史 UI 或测试页面。保留用户数据，角度校准插件继续暂停且不分发。

The installer remains unsigned. Driver changes still require confirmation. Software scheduling tests do not prove USB delivery cadence or game consumption; high-rate input, all connection modes and cross-PC compatibility still need tester feedback. The current installer provides manual version recovery, not online automatic updating.

安装包尚未代码签名；驱动变更仍需确认。软件调度测试不能证明 USB 交付节奏或游戏实际采纳；高回报率、全部连接模式及跨电脑兼容性仍需实测。当前支持手动版本恢复，没有在线自动更新。
