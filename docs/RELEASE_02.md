# FreeInput Orbit 0.2.4

Windows x64 · [上手指南](START-HERE.zh-CN.md) · [Getting started](START-HERE.md) · [数据与权限](DATA-AND-PRIVACY.md) · [第三方声明](THIRD_PARTY.md)

提供 Windows x64 安装版和便携版。安装包未签名，请从 [GitHub Releases](https://github.com/SHUxBUTTERFLY/FreeInput/releases/tag/v0.2.4) 下载，并与随附的 SHA256SUMS.txt 核对。

## 0.2.4 正式版

**手柄映射到手柄，只改你需要的几处。** 在「输出优先」选中虚拟手柄，打开「整套映射」。可用控件按位置配对。已经单独绑定的输入优先。中键点控件可停用或恢复单项，右键查看详情，实际修改参数才会独立成行为。

- **手柄快速映射。** 开启「快速映射」，按住实体按键、扣下扳机或推住摇杆，再点击虚拟手柄上的目标。只在可用的方案中匹配行为。
- **Flick Stick。** 改善摇杆在退出边界附近的漂移和回位跳动。连续反拨时从当前视角转向新方向，取消上次尚未完成的转动。
- **行为记忆。** 分轴时切换查看 X、Y 不会新增记忆。旧记录中只差查看位置的方案会合并，保留原操作层归属。不同的实际参数仍分别保存。
- **操作层与换手柄。** 启动前区分条件不可用、进入后没有有效映射、个别行为不兼容。适配手柄时不同操作层可以各自使用同一控件，原有失效绑定可以保留并单独修正。

**从 0.2.3 升级。** 停止映射，在「设置 → 软件更新」选择正式版并检查更新。安装版和便携版都能在程序内更新。升级沿用已有配置和行为记忆，整套映射默认关闭。每个操作层需分别开启。进入其他操作层时，基础层仍会暂停。

## 0.2.3 正式版

**升级后请检查操作层。** 当任意其他操作层生效时，基础层会整体暂停。若开镜时也需要走路和射击，请把「移动」和「射击」共用到开镜层。旧配置中只保存了部分设置的行为，请检查两端绑定。

- **多层同时生效。** 按住 L2 和 R1 可以同时启用两个层。假如两层分别把 A 绑定为空格和 E，按 A 时会同时输出两个键。列表顺序只决定显示位置。
- **编辑时看清当前层。** 轮盘、控件详情与参数仅显示当前层的映射。点层名，打开「显示基础层」可以只读对照。共用后各层独立调参，自动补齐只用本层记忆。
- **陀螺仪校准。** 使用陀螺仪的映射启动后，留意校准提示并把手柄放稳。新版加强了缓慢转动时的静止判断，校准失败时会提示重试。
- **新映射的默认手感。** 摇杆与陀螺仪的整形默认关闭。直接绑定时会参考加速度计状态和已选输出，例如为方向键组合创建八向区域。
- **启动检查。** 改进 HidHide 列表读取，修复部分环境中启动自检被阻断的问题。

## 0.2.2 正式版

- **操作层。** 为同一层设置多种进入和退出条件，包括双击、长按、摇杆范围与系统光标显隐。行为可以移到其他层，也可以在多个层中共用，各层分别记住实际使用的参数。
- **摇杆与转向。** 同一配置可以同时使用整根摇杆和拆分后的轴。动态范围可分别设置启动和维持的阈值，鼠标视角移动可调拨动转向时间和时间指数。
- **自定义整形。** 陀螺仪支持二维与三维脚本，摇杆和双轴组合支持二维脚本。脚本可读取摇杆输入、定义参数和曲线。
- **设备和映射。** 恢复启动时的驱动检查与修复入口，修正方向键输出、组合成员编辑及连续截图选区。
- **软件更新。** 旧版请手动升级一次。此后可在「设置 → 软件更新」切换正式或测试通道，查看说明并下载安装。安装前会备份工作区。程序会验证更新清单签名和文件摘要。

## 0.2.1 的变化

- **操作层。** 按住或切换一个控件，让相同的输入在不同场景执行不同操作。也可以只改某个行为的参数，例如开镜时降低视角倍率。未覆盖的绑定继续生效。
- **轮盘与控件详情。** 新建操作层后自动选中一个可改名的新行为。用左右箭头切换显示范围，直接查看层名和行为数量。
- **快速映射、按键表和记忆。** 快速映射跟随编辑层，截图导入可以逐行分层。输入和输出分别优先使用同名层中兼容且可用的历史参数。只有成功运行的映射会留下记忆。

升级前请先停止映射、退出并备份配置。操作层由玩家的激活控件切换。[用 A 键试一遍](START-HERE.zh-CN.md#让-a-在商店里购买物品)

## 从 0.1 过来，先看这几处

- **先选游戏行为。** 输入优先、行为、输出优先共享当前配置。可以先分配手柄，也可以先录入游戏键位。输出设备随实际绑定决定。
- **保存与运行分开。** 改动自动保存。点芯片才启动映射，再点停止。成功运行的参数进入使用记录，调试草稿不会产生一串候选。
- **复用设置。** 同一配置可以有不同手柄版本。行为可有别名。快速映射可同时录入两端，按键表可在本地识别，核对后批量导入。
- **调参可预览。** 在控件详情查看按键触发时机、轴范围、摇杆区域、触摸板区域和陀螺仪投影。鼠标视角移动、虚拟摇杆与虚拟传感器分别设置输出。
- **诊断与恢复。** 设置里可检查驱动、导出报告、核查遗留的手柄隐藏状态。安装版支持选择保留的上一版本，包括连续两次安装 Orbit 的情况。
- **自定义滤波。** 在输入陀螺仪的三维处理或二维处理里打开「滤波」，可导入脚本、回放样本和调整参数。参阅[编写指南](CUSTOM_FILTERS.zh-CN.md)。

## 升级与限制

1. 停止映射并退出，备份个人配置。保留 0.1 的 `%APPDATA%\MapperFrontendV02\Profiles` 和已有的 `%LOCALAPPDATA%\FreeInput\Orbit`。请保留整份目录。早期 Orbit 工作区有迁移路径，未承诺自动转换 0.1 的全部配置。
2. 安装或解压到独立位置，先确认当前账户、配置、设备和两端绑定。使用上一版本只改变启动的程序，配置不会自动倒退。
3. 全屏独占、特殊字体、图标和非标准键位表都可能影响截图识别，请逐行核对。手柄能力随固件、连接方式和模式变化。
4. 默认启动会请求管理员权限。只需编辑时可选择普通权限入口。安装器不会自动安装设备驱动。

## English

**New in 0.2.4.** Choose a virtual pad in Output First and turn on 整套映射 to pair supported controls by position in the current layer. Keep explicit bindings, disable individual defaults with a middle click, or edit one to create a separate action. Quick Mapping can also pair a held button, trigger or stick with a target you click on the virtual pad.

Flick Stick handles release near the threshold and rapid changes of direction more predictably. Switching the visible axis no longer creates another preset. Equivalent old views merge while retaining their layer memberships. Startup checks distinguish empty layers from unavailable triggers. When adapting a profile to another controller, separate layers can reuse the same control.

**Upgrading from 0.2.3.** Stop mapping, open Settings → Software updates and check the stable channel. Installed and portable copies keep existing profiles and action history. Whole-controller mapping stays off until enabled per layer.

**New in 0.2.3.** The base layer pauses whenever another layer is active. Share actions you want to keep, such as walking while aiming. Check both ends of older layer bindings after upgrading. Multiple active layers can respond to the same button at once. This release also improves gyro calibration and HidHide startup checks. Shaping starts off for new stick and gyro mappings. Users on 0.2.2 can update from Settings → Software updates.

**New in 0.2.2.** Move or share actions across layers and keep separate settings. Use multiple entry and exit conditions, including cursor visibility. Combine whole-stick and split-axis bindings, tune dynamic ranges and Flick Stick timing, and import custom shaping scripts. This release restores startup driver checks and fixes arrow keys, chord editing and repeated OCR captures. Upgrade manually once, then use Settings → Software updates to choose the stable or beta channel. The updater verifies signed metadata and backs up your workspace before installation.

**New in 0.2.1.** Use hold or toggle conditions to change what a button does or tune the same action differently, for example when aiming down sights. Unchanged bindings stay active. Creating a layer selects a new action you can rename. Use arrows to filter the wheel. Quick Mapping follows the selected layer and captured key tables support per-row layers. Successful runs keep separate input and output settings and prefer eligible choices from matching layer names. [Try the shop example](START-HERE.md#use-a-to-buy-items-in-a-shop)

Download the Windows x64 installer or portable ZIP from [GitHub Releases](https://github.com/SHUxBUTTERFLY/FreeInput/releases/tag/v0.2.4). The installer is unsigned. Check the file against SHA256SUMS.txt.

- Start with the game action, its input or its output. The three views edit one profile. The actual bindings determine which outputs are needed.
- Edits save automatically. The chip starts and stops live output. Successful sessions teach the action library which settings you used.
- Keep controller variants of a profile, match aliases, pair keys and review locally recognized game controls. Tune gestures, ranges, regions, motion and output settings in place.
- Before upgrading, stop and exit. Back up both locations listed above. Keep 0.1 profiles separately. Earlier Orbit workspaces have a migration path. Launching the previous build does not roll back data.
- Check captured key tables before applying them. The installer leaves driver installation to you.
- Import custom motion filters under 3D or 2D processing, replay a sample and adjust the generated controls. Only run scripts from sources you trust.

[报告问题 / Report an issue](https://github.com/SHUxBUTTERFLY/FreeInput/issues)
