# v0.2.0 功能与数学契约

本轮以 `608d5b2b6b2f81d578a0765058d94bb16d2a65e2` 的最后使用版本为行为基线。UI 布局、触摸板与双向映射交互保留；主动改变的是用户要求的滤波强度范围，以及产品版本号。

## 基础映射

输入/输出各保留自己的选择。折叠侧显示另一端关联，可直接选择新映射；识别控件只改变选择，不切换页面布局。共享建立映射区负责配置，删除在关联项完成。

普通按下、短按、长按、双击、释放和组合条件由 Core 判定；每次按压有独立身份。Output 负责合成短动作的可见性与释放，不将两次独立动作合并。旧式 Tap/Hold 保持兼容；阈值与松开同刻的按下/释放按顺序交付。

摇杆环是双轴，中心是按下。摇杆可输出轴、鼠标、Flick Stick、单 Flick 或四/八方向数字目标。方向范围和重叠可编辑，模拟阈值使用迟滞。扳机按实际能力区分单极性轴和数字键。DSE 输出包括 L3/R3、方向、Fn、背键、系统/静音及触摸点击，不以外形替代能力验证。

摇杆与陀螺仪加速共用分段响应函数：局部 `F(t,b)=t/(k+(1-k)t)`，`k=2^(b/25)`；`b=0` 为直线，端点精确，段内单调。端点、控制点及每段弯曲度保留当前编辑逻辑。

## 空间瞄准

- Simple：选择物理轴的角速度，独立时间与历史。
- Gravity-Ray：姿态下的前向射线空间运动，保留自身奇异位置处理。
- AxisSpace：`space_local_pitch / LocalPitch`，水平剔除本机 Pitch 的贡献，垂直用本机 Pitch。
- AxisRay：`space_usb_latitude / UsbLatitude`，相应水平投影，垂直用射线纬度变化。
- 原始 IMU 穿透：以统一物理单位传递 Gyro/Accel，再由目标报告适配；不运行空间算法或二维滤波。

空间投影之后进入二维 AimFilter，再到二维整形/加速与目标映射。单位为弧度、秒和 rad/s；编辑器的 °/s 与毫秒在配置边界转换。鼠标与 Flick 共用 counts/360。Virtual IMU 使用单位增益和游戏空间反求，合成一致的 Gyro/Accel；不能把鼠标灵敏度追溯应用到虚拟 IMU。

陀螺仪启停支持按下关闭、按下打开和按下切换，键/轴阈值配置属于 Core；普通按键映射与监看不随启停关闭。姿态预览展示原生测量融合姿态，不伪装成游戏摄像机的实际姿态。

姿态映射为本机轴转动手势：使用 Input 的测量时间，在 1–5 秒滑动窗口内积分六个方向的转动量，不设初始姿态原点、不使用加速度计。达到触发角度即输出；保持模式反向累计达到独立回位角度后释放，非保持触发短输出并立即开始识别下一次手势，无需回位。启停仅门控输出，二维响应、滤波和空间投影不参与。默认触发 40°、反向回位 20°、检测时间 3 秒。

未取得零偏时，合法测量可直接进入映射。新版在接入后持续观察，取得有效结果后停止自动学习。自动窗口至少 10 秒，瞬时转速上限 0.65°/s，约一秒的分段均值上限 0.2°/s，全窗均值上限 0.15°/s。有加速度样本时还要符合重力大小与方向稳定条件。绕重力方向的极慢匀速运动与固定漂移可能无法区分。较大的静止偏差可由玩家保持静止后手动校准。

首次采样或切换零偏时从当前样本重建积分时间基线，清除旧的姿态与滤波历史。原始穿透仍发送原始测量。手动校准要求约 3 秒、至少 32 个独立采样，失败保留已取得的有效零偏。断开、换设备时清除。手动绑定、常用设置、行为记忆、跨层复制和自动补齐均不携带设备零偏。

## 滤波 v2 强度量尺 / 参数版本 5

三条曲线与 WDP、Peak Stop、组合模式均保留。新 3%=旧默认15%；新20%=旧100%。0%是该曲线最小强度，**无滤波/Raw 才是严格旁路**。

0–20 按旧表每五级取样；20–100 以旧最大参数为锚点扩展。正时间/速度量几何插值，比例量线性插值。上端允许 WDP 最大抑制0.9、Peak0.8、总修正0.95；窗口联动增加观察窗/主运动时间，多参数探索同时调整事件、混合和停止检测。具体端点与全部909组在 `tools/generate-filter-strength-v2.py` 和 `frontend/service/filter-strength-families-v2.json`。

旧已保存参数不随新滑条自动增强：载入时保留实际数值，标为自定义；再次拖动才应用新曲线。打开高级模式显示同一实际参数，不再计算另一组。参数版本1–4继续按各自范围和语义解析。

新上限是实验范围，不是已证明最佳的手感校准，也不保证每条真实轨迹上的抑制量单调。仍禁止放大、逆向输出、无输入尾巴；允许更积极地损失主动运动，由用户后续试验比较。滤波窗口、事件与状态按来源/绑定隔离，Raw 切换清理旧历史。

用户测试原始记录位于源码目录之外的私人归档。B001–B003 是鼠标输出，当时 UI 的 AxisRay 实际接入 AxisSpace；后续修正后的 AxisRay 评价必须作为新条件记录，不能混算。

## 触摸板

原生穿透与区域映射互斥。区域默认不可重叠，可显式允许。每触点每次重新接触重新确定落点；可选固定中心、落点半径或到区域边缘归一化。落点区域与圆形落点静止区是不同参数；范围预览表示幅度，不代表固定接触位置。

静止区边缘连续映射到零，区域边缘对应满幅。区域外保持/持续/停止按配置执行；摇杆默认保持、鼠标默认持续、Flick默认停止。方向性滑动含上下左右独立目标。速度型单 Flick 的0–100对应 `10*(p/100)^2` 触摸板比例/秒；摇杆式 Flick复用独立 Flick 引擎。

鼠标可按区域边缘 counts，或共享 counts/360 的百分比配置。触摸/点击可与 Flick共存；最低速度门槛不是点击识别的替代品。

## 证据边界

模块回放证明被测输入下的数学/时序，报告检查证明字节和能力契约；它们不证明某款游戏一定采用同一灵敏度、协议或动作采样。真实硬件、Steam/游戏、蓝牙质量及多玩家手感需要分别标记，见 CAPABILITIES 与本轮收口记录。

## 曲线节点平滑与工作区恢复

摇杆和陀螺仪加速支持中间节点自动平滑。节点坐标保持不变，相邻段使用共享调和平均切线的单调 Hermite 插值；非平滑段继续使用既有有理曲线。手动编辑区间弯曲程度解除该区间端点的平滑状态。预览与 Core 使用相同计算；陀螺仪设置随目标编译到简单/四元数处理路径。

陀螺仪“自动平滑相接”同时处理加速起点与终点：通过 `acceleration_boundary_smooth` 把两端切线设为水平，与1倍和最大倍率的水平段连续相接。没有中间节点时为 `3t²−2t³` 的 S 曲线；有中间节点时保持其坐标并平滑连接。旧配置缺省为关闭，保持原曲线。新建姿态配置默认40°触发、20°反向释放、3秒检测；已有配置不改写。

自动保存默认开启时隐藏手动保存按钮。编辑/编译与应用运行仍分离，不自动切换游戏中的运行版本。Host 独立保存最后的配置/草稿、自动保存设置和主题至 `%APPDATA%/MapperFrontendV02/workspace-preferences.json`，不放入 Profiles 列表；正常关闭前再次记录。损坏记录另存 `.unreadable`，不删除个人 Profile。

## 基础映射的摇杆单轴

可视化摇杆选择XY，列表额外提供LSX/LSY/RSX/RSY及虚拟左/右摇杆X/Y。XY可到XY或单轴；单轴仅到单轴，支持跨轴/跨摇杆。XY到单轴按输出轴名取输入分量，保持径向处理；独立单轴编译为轴向死区和响应曲线，仅写一个目标HID轴。编译器拒绝单轴到双轴、按键及Flick等非单轴目标。新增选项限于基础映射，不扩大陀螺仪、触摸板和姿态的输出菜单。


## 可配置组合按压

组合判断属于 portable Core 的 `src/core/mapping/chord_condition.h`；`AdvancedButtons` 管理每个来源、每条绑定的按压时刻与输出生命周期。前端只编辑成员、形式和窗口，不自行判断真实输入。

- 同时按住：主键与所需成员同时保持按下即可，无组合时间限制；成员松开后重新按下可以再次触发，不要求主键先松开。
- 限时、不限顺序：任一模式按主键与每个成员的按下时刻之差判断；全部模式要求所有参与按键从最早到最晚的跨度不超过窗口。
- 限时、主键先按：成员的按下时刻必须晚于主键，且不超过窗口；多个成员之间没有顺序要求。单次输入样本中同时出现的边沿不能证明先后，因此不认作此模式的有效顺序。
- 任一需要主键和至少一个合格成员；全部需要主键和所有成员。条件满足后窗口不会让已按住的输出自行超时；必要按键松开即释放。断连和配置切换仍由 Core 清理输出。

新配置的 `button_behavior` 增加 `chord_mode`（held/unordered/ordered）、`chord_match`（any/all）、`chord_window_ns`。held 的窗口为0；限时窗口为1–2000ms。旧配置不带这三项，仍走原有组合判定；在编辑器中编辑旧组合时，以原先实际使用的80ms载入限时、全部成员模式。没有添加成员的新组合保留编辑草稿，但不编译出可触发的绑定。

每个组合可以单独配置成员和窗口。它继承普通按键的独立/互斥关系；互斥组合成立后仅消费实际参与的按键周期，任一模式未参与的其他成员不被消费。独立普通按键仍可与组合输出同时生效。滚轮等脉冲输出仅在组合从未成立变为成立时发送，不在保持期间重复发送。


### Adaptive control canvas and closing the window (2026-12-02)
- Controller frames use the available panel width. Control sizes grow moderately (up to 1.5 times the 600-unit baseline); horizontal centers spread across the actual canvas. Drag coordinates and limits use that same canvas. Stored offsets retain their original normalized coordinate system, and resizing does not rewrite a saved layout.
- Native stick clicks stay at stick centers in both full and button-only views. Button-only visuals expose the actual click endpoint, never a synthetic axis capability. Custom unknown HID controls are not guessed from their labels.
- Mouse controls grow within their panel; keyboard geometry is unchanged. The redundant mapping-page instruction is removed.
- Windows apphost product and file description are FreeInput; internal assembly names are unchanged.
- Close defaults to a themed Exit / Minimize / Cancel choice. Remembering a choice stores it in host-owned window-settings.json, separate from profile and workspace checkpoints. Settings can restore Ask every time. Minimize does not cancel the page, stop the session, or release outputs. Explicit Exit runs the existing cleanup before closing. Verification and failed startup bypass the prompt.
