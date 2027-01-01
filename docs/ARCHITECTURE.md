# FreeInput 架构与版本边界

## 新版 Orbit

行为目录、参数历史、设备转换、兼容性和唯一性补齐由 [C++ 工作区](../src/config/workspace) 与 [核心规则](../src/core/workspace) 管理。编辑器向 [映射 SDK](../sdk/mapping/README.md) 发送草稿差异或命令。宿主展示结果，管理用户授权和会话生命周期。执行时按独立操作实例与槽位区分公共状态和私有参数。行为名称和相同的设备端点都不能决定是否共享实例。

[Windows 运行库](../sdk/runtime/README.md) 提供设备枚举、预览、准备、启动、暂停、停止和诊断。FreeHid 在输入边界翻译私有协议。FreeInput 消费标准 HID 数据。实体摇杆、触摸数据处理和通用区域判定独立。常规路径从标准报告进入 C++ 执行计划，再向桌面或虚拟设备交付。界面刷新与设备报告分开排队。

所有配置经由同一个 [C++ 执行器](../src/core/execution)。触摸板由 [独立接触处理器](../src/core/touch/contact.cpp) 生成位置、位移、速度和手势。物理摇杆与区域摇杆各自完成输入处理，随后使用 [同一套区域判定](../src/core/geometry/regions.h)。旧的 C# 触摸执行模块仅供离线对照。见 [P7 验证范围、构建和回退](REFACTOR-P7.zh-CN.md)。

### 自定义整形

- 配置解码时将设备按键顺序和标准轴解析成 `ControlContext`。核心从同一份输入观察值生成只读快照，Lua 适配器按值复制。脚本无法访问设备句柄或输出通道。
- 陀螺仪按有效测量时间处理，摇杆和双轴组合在校准与方向校正后按物理报告处理。整形实例独立于方向、区域判定和触摸板。

- `src/config/filter_package.cpp` 解析滤波清单。`behavior_plan.cpp` 将阶段配置解码为有序的版本引用和参数。
- `src/core/filters/contract.h` 定义采样、处理实例与工厂。运动处理管线只了解数值、时钟和滤波顺序。一个操作的多个行为槽共享一次处理结果，独立操作、处理阶段与回放会话分别持有状态。
- API 2 在创建处理实例时登记阶段。一次整形中，各接入点复用该实例，按列表顺序处理当前值，合并成功调用的逐轴跳过请求。请求随本次调用结束而丢弃。处理管线负责运行内置模块，脚本不能改写配置。滤波旁路只替换对应轴的输出，历史继续更新。
- API 3 增加归一化曲线参数和可选监看数据。清单默认值和配置编辑值使用同一个解码器，处理实例持有自己的曲线。绘图只消费声明、参数和观测结果，无法注入脚本界面。无界面宿主可直接处理相同配置。
- `src/app/filters` 管理本地库、受限 Lua 执行、验证和诊断。预览、回放与实时映射使用同一工厂。准备执行图时固定目录快照，采样期间无需查找脚本文件或访问界面。
- SDK 的宿主提供可信目录。Orbit 负责文件选择、界面和附件确认。配置内只记录版本与参数，脚本附件与配置文档分离。第三方宿主可直接使用[映射 SDK](../sdk/mapping/README.md)。

## V1 独立构建

以下章节记录旧版 React、WPF Host 和 Windows App 的运行链。新版客户端无需启动这条链路。

## 模块树与状态所有权

```text
src/contracts           跨层值类型：来源、测量时间、HID 字段、输出与运动结果
src/input
  translator / freehid  独立私有协议翻译器；公开输出仅标准 HID 描述符与报告字节
  standard_input_session FreeInput 输入接入；原生 HID 直达解析，私有接口经公开翻译接口
  device_runtime        协议内部设备生命周期；不作为 App 的私有帧入口
  report_router         报告分发；logical_devices / joycon_pair 负责逻辑聚合
  generic_hid           描述符解释；standard_hid_output 为协议无关 HID 转换
  native_state          原生更新/轮询快照的明确来源语义
  protocols             PS4、DSE、Switch、Switch2、Xbox 各协议及测量时钟
src/core
  state/input_state     原始帧到可选字段、边沿及来源状态，不做平台读取
  state/temporal        deadline、层、旧 Tap/Hold；委托高级行为/模拟触发
  mapping
    basic_mapping       绑定验证与贡献生成
    button_behavior     单次按压、长按/双击/释放等手势
    advanced_buttons    按来源和绑定管理手势，生成动作身份
    analog_conditions   阈值与迟滞状态
    stick_processing    双轴/死区/响应曲线
    trigger_processing  单极性行程与区间
    response_segment    摇杆与陀螺仪共用的纯曲线函数
    flick_stick         快速转向、扫动、释放抑制、重新布防
    basic_motion        持有速度积分、Flick 实例与小数残差
  gyro
    calibration         公共来源级零偏校准
    posture             相对姿态原点、六向角度迟滞、保持/单次触发；不依赖 Windows
    simple_pipeline     Simple 的时间、滤波与目标状态
    quaternion_motion
      math / attitude   纯数学、姿态估计
      trajectory        虚拟轨迹
      gravity_ray_aim / space_aim / laser_pointer / spherical_direction
                        各自定义的空间投影
      aim_matched_imu / imu_synthesis
                        目标空间反求、虚拟姿态、相容 Gyro/Accel
      pipeline          编排上述组件，按来源/运动 ID 隔离历史
    filter
      statistics        时间窗、二维统计、安全约束的纯运算
      config            版本化参数和合法范围
      reversals         反向事件、有限历史
      analysis          W/D/P 与进入强度状态
      peak_stop         独立速度历史、减速与停止确认状态
      engine            WDP/Peak Stop 组合、生命周期、诊断
    motion_shaping      二维整形、缩减、加速
    target_mapping      counts/360、摇杆单位转换
    clutch              陀螺仪启停输入与模式状态
  touch
    motion              区域几何、落点、静止区、鼠标/摇杆/Flick 数学
    actions             每触点/区域的接触、点击、滑动和输出生命周期
  profile               类型、验证、编译索引与目标声明
  composition           数字拥有关系、模拟竞争、向量合成、相对增量
  core                  上述业务编排、原子换配置、断连清理
src/output
  output                适配器契约和能力
  runtime               有界队列、交付、故障、排空与结束
  synthetic_hold        从真实交付开始计时的短动作可见性
  digital_delivery      物理保持与合成序列的目标所有权
src/config              JSON / Profile 解析和序列化；消费 Core 配置 API
src/app                 生命周期编排、预检、观测、控制命令
src/platform/windows
  input                 HID、USB、GameInput、XInput 的 Windows 边界
  hidhide               安装发现、进程允许、会话拥有的隐藏/恢复
  output                SendInput、虚拟设备适配、反馈路由和报告编码
frontend/host           WebView2、存储、通信、会话管理、错误诊断
frontend/service        设备发现/命令分发；profileCompiler 只翻译配置
frontend/spike/src
  product               编辑器、独立模型、可视化、真实服务状态
  testing               独立模拟工作区，仅 verification 构建可启用
```

## 依赖规则

Contracts 不导入 Input/Core/Output 实现。Input、Core、Output 各只依赖本层与 Contracts；Configuration 可依赖 Core；Portable App 组合它们。`windows_main`、`windows_sources` 是明确的 Windows 组合根。Core 子模块不反向导入 `core.h` 编排门面。

`tools/check-architecture.py` 检查直接及传递 include 图、循环和平台越界；CMake 再检查构建目标链接及源码防火墙。命名空间保留旧 API 名称不意味着归属仍在旧模块。前端的预览数学只服务画面，正式运动结果由 Core 计算。

## 时间与交付

字段身份与时间样本分开处理。`contracts/hid_value_identity.h` 统一解释同一 Variable 值数组中的元素归属；字段列表和归一化使用同一规则。Report Count 中不同 Usage 的轴/按键不会因此被合并为时间样本，Collection、Report ID 和独立字段仍保留各自身份。配置编译测试必须经过正式的标准描述符解析入口，不能用协议内部声明代替，也必须覆盖开启的陀螺仪映射。

`timing/report_rate.h` 统计实际收包间隔，`timing/stream_rate.h` 统计准备后时间线的间隔，`timing/batch_window.h` 识别窗口关系。这些模块不认识设备型号、协议和输出目标。当前 `input/sample_timeline.h` 为陀螺仪与加速度提供语义适配；未来其他多样本 Usage 需要相应语义适配，而不是通过型号新增特殊倍率。App 只把同一条准备后的时间线提供给 Core 和只读监看。监看分别展示报文频率与各流样本频率，并区分时间线估计和设备时间戳；不反向设置输出时钟。

设备测量时钟、报告到达时间、原生观察时间与提交时间分开记录。相同数值的有效 IMU 样本不会仅因数值相同被丢弃；UI 快照不能作为新测量。AxisMotion 可推进持有速度，Gyro 只消费新的有效测量。来源以身份、实例/连接代次以及对应传感器字段区分。

报告队列/事件队列有容量与失败计数；溢出不能伪装成成功。Output 区分状态、数字边沿、相对增量和传感器样本；短动作从成功提交开始计时，并在独立动作之间保留释放。设备反馈返回平台适配器/原始设备执行器，不能绕回 Core 的输入来源。

### 批量 IMU 的逐样本交付

FreeHid 保留标准 HID 描述符、原始报告及其中全部样本，不根据数值重复猜测是否丢弃。`input/sample_timeline.h` 在消费者侧生成逐样本视图：普通按键状态保留，边沿只发生一次，相对输入只消费一次。`app::OrderedInputProcessor::process_ordered` 是 App 的正式入口；按 `ordered_prefix`、最终帧顺序交付。旧 `process` 保留供批次分析和兼容调用，不是正式逐样本输出入口。

鼠标、摇杆、穿透和虚拟 IMU 都使用同一条逐样本处理路径；鼠标小数余量跨样本保留。每步是不可合并的完整输出状态，不能只保留第三步。`output/sample_pacer.h` 在独立输出工作线程上将来源样本时间锚定到单调时钟：例如 60 包/秒、每包 3 个等间隔样本，稳定后每约 5.56ms 提交一次，包括跨包边界。该调度不属于设备协议解析，也不向 FreeHid 写入伪造的设备时钟。

有可靠测量时钟时使用测量间隔；没有时由 `timing/batch_window.h` 先观察连续窗口关系：持续的滑动窗口只追加新位置，重复快照按观察到的更新节奏建立状态保持时钟，证据不足则保留整批；不能用单次值相同判断旧样本。随后使用到达时间与重构后的有效步数估算，明确标为 Estimated。判定快慢使用重构后的样本时钟与报文时钟；较慢的传感器不会阻塞普通控制报文，较快的时间线跨不同新增数量的报文保持相位；无设备时钟时用有界的小幅相位修正跟随收包，防止变化中的周期估计累积为持续延迟。只有一组保留样本的普通速度路径，不继续套用三组批次的额外等待。没有可靠时钟的多样本输入先暂存首包，由后续实际到达建立启动间隔，再按原顺序交付判定后保留的样本（证据不足时保留全部）；不把固定 5ms 当作设备周期。到达估计不是硬件采样率声明。均匀展开需要批次跨度的因果缓冲（上述例子约 11.11ms）；无时钟路径还增加一个启动收包周期的延迟。稳定的 8kHz 收包按每包三样本可生成约 41.67µs 的样本时间间隔，但实际提交吞吐取决于 CPU、Windows 调度和输出驱动，不声明硬实时 24kHz。发送期限使用本次收包时捕获的单调时钟加该样本的计划等待量，不把上一次工作线程迟到的实际执行时间不断累加到后续期限。启动时补交的旧包会扣除已经等待的收包时间。迟到后向收包相位恢复；恢复期间相邻提交至少间隔半个样本周期，避免瞬间补发，稳定输入下仍按完整样本周期发送；队列仍有界，背压、过期和失败可观察。鼠标过期检查只扣除启动缓冲与本批次有意等待的时间，仍检查额外积压，不能因第三样本等待超过 8ms 就误删它。

输出适配器仍按目标协议编码：Sony 和 Switch 2 的运动时钟使用来源间隔；Switch Pro 的每份线缆报告仍有协议规定的三个历史位置，逐样本提交不意味着改写其协议。工作线程提交间隔、Windows/驱动真正交付间隔、游戏读取间隔不是同一项证据；离线测试不能证明后两者。停止会终止生产并完成既有释放/排空流程，取消路径不会继续发送未到期样本。

## 生命周期

App 拥有设备、Core 和 Output 会话。关闭先停止生产，再提交释放、排空和恢复会话拥有的隐藏状态。Host 请求已有 App 停止路径；不会以杀进程替代正常设备恢复。无关 Profile 修改保留仍有效的来源校准；不兼容的运动配置重新建立其专属历史。

Profile 原子编译/替换不允许半份生效。保存版本、运行版本和编辑草稿分开。个人数据路径继续使用 `%APPDATA%/MapperFrontendV02/Profiles`，产品改名/版本升级不迁移或覆盖它。

## 局部扩展

### 视角动作与输出监看

`core/mapping/camera_actions` 独立持有固定转角、回中序列的边沿与截止时间状态，消费已求值的数字贡献；Core统一推进时间并在断连、替换配置及关闭时清理。配置编译层只翻译共用360° count、角度和触发参数，Windows输出仍通过既有鼠标事件适配器，不在UI或Host重写计时序列。

输出监看由App在输出接口成功提交后生成，沿既有UI状态通道传输；Host附带运行快照的输出型号，前端 `OutputMonitor` 按输出描述符呈现。它和实体输入的可视化作用域分离，不能拿编辑中的草稿或原始输入替代已运行输出。监看不参与实时映射，也不代表游戏已经采用输出。

### 可选游戏校准插件

`plugins/game-calibration` 是独立 PC 测量进程。Domain 持有测量步骤、首次回归判定与纯结果；Vision 负责手动截图选点的对齐、移动景物身份与原位识别；Windows 实现捕获时间戳、输出、逐帧记录/结果存储，WPF 仅负责交互。Host 只发现固定插件目录、校验清单、启动及读取结果，不引用 OpenCV。历史四方向模型以 schema=1 JSON 导入草稿，正式编译器再次校验并将 `game_response` 写入目标映射；当前0.3.7整圈表与逐帧记录是独立结果类型，不能冒充旧四方向模型导入。Core 的 `gyro/game_response.h` 只做纯查表反求；不依赖插件存在，可复用到 USBMapper。旧图像到转角流程只保留历史格式回归，不在当前整圈测量中调用。

桌面会话和校准进程共享输出占用锁，避免同时驱动游戏。校准输出具有独立超时和失焦归零，退出关闭其自己创建的虚拟设备，不修改实体隐藏状态。未来鼠标/虚拟 IMU 测量通过独立输出适配与结果类型扩展；不把 PC 视觉依赖放进 Core。

完整构建默认不包含插件；`-IncludeGameCalibration` 才附带插件目录。`tools/build-game-calibration.ps1` 可独立发布插件，随附运行库、依赖许可证及独立清单。无插件也可读取已校准 Profile；缺少模型时继续使用原有手动摇杆参数。

- 新手柄：协议/平台适配 → 统一字段与身份；不能在 Core 按设备名猜布局。
- 新映射：独立 Core 行为与状态 → 贡献/目标契约 → 编译验证 → UI 配置。
- 新空间算法：单独投影函数与测试，复用校准/二维处理，不能替换其他策略的公式。
- 新输出：平台适配器声明能力、编码与释放；理想运动与报告量化分开。
- 新 UI 编辑器：消费配置模型与服务；不新增实时线程或私有映射状态机。

Windows CLI 较大，但承担组合与诊断入口，不是第二套映射算法；Native Bridge 的设备 SDK 编码仍在平台层。后续拆分应以真实职责变化为依据，不按文件行数机械拆文件。

手动选点模式：SelectedLandmarks仅在输出前对齐截图；LocalOriginMeter在每个初始点附近比较局部图案；LocalOriginGate只处理离开与全部重合。中途消失不作为异常，不引用自动模式的路径门控。


## 可选虚拟鼠标（Windows 输出适配器）

启动确认以编译后的鼠标目标为准：普通绑定（包括姿态、触摸板、摇杆、按键和视角动作编译后的目标）及空间瞄准鼠标输出，均可选择标准 SendInput 或虚拟 HID 鼠标。选择只作用于本次会话，不改变 Profile 的数学处理、按键语义或原始输入描述。键盘仍用标准路径；纯键盘或纯虚拟手柄配置不显示鼠标选项。

`platform/windows/output/hid_mouse_api.*` 保留鼠标按键状态，将相对 counts 交给独立传输接口；`hidmaestro_official/mouse_transport.cpp` 在已授权会话打开时创建独立虚拟鼠标（内部预留槽 255），复用现有 SDK。所有移动仍经正式输出队列及样本节奏调度。相对增量不复用为状态，不因按键报文重复运动。SDK 根据有符号 16 位字段分段较大增量；不能把越界值截断。停止时释放本会话持有的按键、归零并销毁设备；失败不会静默回退到 SendInput。

这是一条独立虚拟 HID 路径，不是 reWASD 的实体鼠标关联功能，也不声明 Valorant/Vanguard 接受输入。参考来源：reWASD 官方 Input Devices 文档 <https://help.rewasd.com/preferences/input-devices.html>；DS4Windows 维护文档 <https://kanuan.github.io/DS4WSite/troubleshooting/kb-mouse-issues/>（FakerInput）。本实现未引入 DS4Windows/FakerInput 代码或额外驱动。新增 profile 使用本地实验虚拟标识，不是已分配给实体硬件的 USB VID/PID。
