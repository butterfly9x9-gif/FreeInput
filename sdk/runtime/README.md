# FreeInput 原生运行库 v1

Windows x64，C 接口定义见 [runtime.h](include/freeinput/runtime.h)。宿主可以是命令行、游戏工具或另一个桌面客户端。运行库不读取 AppData 个人配置。传入的内容是编辑 SDK 导出的 UTF-8 工作区文档，使用其中正在选择的配置和已经确定的绑定。

## 不启动映射的检查

在仓库根目录运行以下命令。可用 `FETCHCONTENT_SOURCE_DIR_GAMEINPUT_SDK` 指向本地 Microsoft.GameInput 4.0.306 解压目录。

```powershell
cmake -S . -B build/runtime -A x64 -DMAPPER_BUILD_WINDOWS_PLATFORM=ON -DFI_TEST_LIVE=ON
cmake --build build/runtime --config Release --parallel 4
ctest --test-dir build/runtime -C Release -R "^live_" --output-on-failure
& ./build/runtime/Release/freeinput_inspect.exe
& ./build/runtime/Release/freeinput_inspect.exe --sources
```

[检查工具](examples/inspect.cpp) 只依赖公开头文件和导入库。无参数时查看环境，`--sources` 列出来源。传入文档路径和来源 key 后可查看计划、排除原因和初始状态。检查工具不创建虚拟设备，不发送按键。

## 系统光标

含[光标条件](../mapping/README.md#系统光标)的运行计划在映射生效期间自动监听 Windows 系统光标。同一会话的所有操作层共用一份状态。显隐需稳定约 30 ms，监听线程每 100 ms 复查一次。暂停、断开和停止均释放监听器。

运行库不记录窗口和进程。切换窗口只请求一次新的光标读数。比如从隐藏光标的游戏切回显示光标的桌面，会触发「光标出现」。再切到同样显示光标的浏览器，不会重复触发。游戏自行绘制的光标未必会改变系统光标状态。

FreeInput 编辑器回到前台时，桌面客户端通过暂停接口释放映射输出。离开编辑器时重新采样，首个有效状态只用于判断持续条件。第三方宿主可自行决定何时暂停。

## 接入

1. 从 `fi_runtime_sources_v1()` 选择来源。原样保留返回的 key，界面不使用列表下标标识手柄。名称相同的设备仍可能有不同的 key。
2. 调用 `fi_runtime_prepare_v1(document, key)`。返回空指针时读取 `fi_runtime_error_v1()`。已绑定设备的配置需要匹配设备及签名，换设备用编辑 SDK 先做兼容性转换。准备期间不会接管输出。
3. 读取 `fi_runtime_status_v1(handle)`。检查 `plan.actions`、`plan.targets`、`plan.issues` 和 `plan.notes`。不完整、不支持或冲突的行为整条排除。无可运行目标时无法启动。
4. 由宿主取得用户授权，显式传入权限位并调用 `fi_runtime_start_v1`。权限不从文档读取。一次准备只允许启动一次。返回 1 表示已开始运行或在等待原设备，实际状态以诊断为准。
   如果需要行为记忆，按[配置事务协议](../mapping/README.md)确认实际启动和已生效的调参。宿主以运行状态为准，单纯获得启动权限或等待重连都不写入记忆。
5. `fi_runtime_pause_v1(handle, 1)` 暂停并释放，参数 0 恢复。宿主决定前后台策略，运行库自行等待输入和计时。暂停期间仍会尝试恢复原设备的监看，重连后保持暂停，恢复运行前不会送出映射。监看帧的 `segment` 是传感器计时段，转交回放接口时写入 `imuSegment`，`timeNs` 写入 `reportNs`。断开设备时单独发送停止帧。
   暂停时（包括校准采样中），可调用 `fi_runtime_retune_v1(handle, document)` 重新编译同一配置。仅在动作、输出绑定与端口、传感器要求兼容时替换处理器，保留连接、校准和授权。调用期间由宿主串行访问句柄。返回 0 时不可确认新参数，若要更换输出，请先停止并重新启动。
6. `fi_runtime_stop_v1(handle)` 需等后台线程完成清理。调用 `fi_runtime_close_v1(&handle)` 也会先停止，成功后清空指针。返回 0 时保留原句柄，读取状态并在问题处理后重试。禁止同时销毁或卸载仍在使用的库。

| 权限位 | 授权范围 |
| --- | --- |
| FI_ALLOW_DESKTOP | 键盘和鼠标事件 |
| FI_ALLOW_VIRTUAL 与 FI_ALLOW_MAINTENANCE | 虚拟手柄创建和官方 SDK 可能执行的维护，两项必须分别明确授权 |
| FI_ALLOW_FEEDBACK | 向选定的单一实体来源回传单一虚拟手柄的震动。多目标、双手柄组合请关闭此选项 |
| FI_ALLOW_HIDHIDE | 仅对所选的可确认物理接口启用隐藏，使用既有的所有权和恢复日志规则 |

启动还可附加两个选项。`FI_START_PAUSED` 使会话在消费第一份映射报告前暂停。`FI_MONITOR` 为同一输入流启用独立监看队列。使用 `fi_runtime_preview_v1` 或独立读取器的 `fi_sources_read_v1` 依次取样，直到返回空字符串。一个报告内可以有多次测量。`motionSample` 为假时沿用上一段号，不能再次积分。`ageNs` 记录从接收到读取的耗时。积压超过 512 份报告时，监看端会先返回 `{"discontinuity":true}`，客户端应清空观测状态再继续。实际输出有独立队列，监看中断不触发真实设备重连。返回的字符串应在同一线程下次调用前复制。监看采样频率不影响映射节拍。这两项均不授予输出权限。可参考 [RuntimeClient](dotnet/RuntimeClient.cs)。

Windows 虚拟输出使用项目的 `tools/build-official-bridge.ps1` 生成的 NativeAOT 桥。将 ABI 20009 的 `OfficialBridge.dll` 与运行库放在同一目录，`profiles/` 使用 `profiles/hidmaestro203-source-follow/` 的内容。桥提供官方设备协议，计划、调度、编码、恢复与释放由 C++ 负责。键鼠路径不加载这个桥。环境查询中的文件存在标记不代表驱动已安装或获准使用。

## 传感器保护与重新校准

只有四元数投影需要加速度计。姿态触发和简单模式使用陀螺仪角速度。原始穿透保留角速度和可编码的加速度，设备没有加速度计或加速度向量无法编码时，该向量按零上报。

启动前读取 `plan.actions` 和 `plan.issues`，向玩家说明哪些行为会跳过。设备声明缺少加速度计时，四元数所在行为会报告 `missing-sensor` 和 `controller.accel`。其他可用行为可以启动。

包含四元数的计划在隐藏手柄或创建输出前验证加速度计，最长等待 4 秒。启动时轻轻倾斜手柄。宿主需同时检查 `state` 和 `gravity`。检测到异常或无法确认时，`gravity` 为 `rejected` 或 `unconfirmed`，默认在本次连接停用四元数处理并释放对应输出。仍有其他可用输入时会话继续，否则启动失败或停止运行。断开重连后重新检测。

需要让玩家选择时，在启动参数中加上 `FI_REVIEW_GRAVITY`。首次连接验证失败时，启动调用返回成功，`state=review`，此时尚未隐藏手柄、打开输出或运行映射。请提示玩家推荐使用简单模式，四元数可能产生错误结果。调用 `fi_runtime_resolve_gravity_v1(handle, 1)` 确认继续，传 0 执行默认跳过逻辑，或调用停止接口取消启动。仅在当前连接生效。确认后 `gravity` 保留检测结果，使用 `gravityBlocked` 判断是否实际跳过，确认前不要记录行为记忆。设备未声明加速度计时仍按缺少传感器处理。

设备监看和处理陀螺仪的映射会话均可自动校准。连续静止约 10 秒后才会采用本次连接的零偏。映射无需等待校准完成。原始六轴穿透保留原值，零偏不写入配置或行为记忆。

- 监看时通过 `fi_sources_read_v1` 持续读取，调用 `fi_sources_recalibrate_v1` 请求手动校准。经 `fi_sources_poll_v1` 读出的原始报告保持原样。
- 已暂停且处理陀螺仪的映射会话可调用 `fi_runtime_recalibrate_v1`。返回 1 表示已受理。保持手柄静止约 3 秒，允许期间恢复映射或调整兼容参数。读取 `fi_runtime_status_v1` 的 `calibration`、`calibrationSamples`、`sessionBias` 和 `gravity`。`observing` 为自动观察，`collecting` 为手动采样，`ready` 为成功，`failed` 时仍保留上次有效零偏。
- 同一物理连接需要在监看和运行间切换时，用 `fi_calibration_create_v1` 创建句柄。先用 `fi_sources_calibration_v1` 在首次读取前关联，关闭监看后用 `fi_runtime_calibration_v1` 在启动前关联。关闭运行会话后可交还监看。宿主须串行交接，同一时刻只允许一个读取者。仅已完成的结果可跨时钟沿用，采样窗口重新开始。拔出、切换设备或关闭宿主时调用 `fi_calibration_free_v1`。未关联句柄时，后端独立管理各自的校准生命周期。
- 监看 JSON 另含 `gyroBiasDps`（有结果时）、`gyroActive` 和 `triggerActive`（有对应轴时）。组合键和启停条件采用这些状态，显示用的整数百分比只用于绘制。

## 实体手柄隐藏

- `fi_runtime_visibility_v1(nullptr)` 只读检查当前进程与 HidHide 状态。传入与准备计划相同的来源 key 可以核对实际物理接口。这个查询可能启动多次 HidHideCLI，宿主应在工作线程按需调用，避免逐帧轮询。返回空指针时读取 `fi_runtime_error_v1()`。
- `state` 为 `readable` 表示全局查询成功，`ready` 表示所选接口核验成功。`missing`、`unreadable`、`inverse`、`unverified`、`other-devices` 分别表示缺少工具、读取失败、反向应用列表、接口无法核实、启用全局隐藏会影响其他设备。`recoveryJournal` 需要单独检查。已有恢复记录时不能开始另一个隐藏会话。
- `cloak` 表示全局开关，`listed` 为隐藏列表条数，`allowListed` 指当前进程。`selectedHidden` 只在接口可确认时返回，表示开启全局隐藏且所选接口全部在列表内。结果不包含设备路径，也不能证明某一游戏实际如何读取手柄。
- 取得用户同意后，在启动权限中附加 `FI_ALLOW_HIDHIDE`。仅键鼠输出也可以使用。启动时重新核验，授权仅覆盖所选物理接口。应用登记、设备隐藏及全局开关通过核验后，运行状态的 `visibilityHeld` 才为真。此字段记录会话持有的隐藏状态，要查看外部更改请重新查询。
- 暂停期间继续隐藏，断开时先恢复，稳定来源重连后重新申请。停止或关闭时仅撤回本次更改。恢复失败须保留句柄重试，异常退出后先人工核对恢复记录与 HidHide 实际设置。

## 诊断和回退

- `prepared / active / paused / waiting / failed / cleanup / stopped` 分别表示准备、运行、暂停、等候同一设备、故障、清理未完成和已停止。
- `locked` 表示仍持有输出锁。`reason` 和 `detail` 记录故障类别和最近的适配器错误。`cleanupErrors`、`feedbackFailed` 即使停止成功也可供事后检查。
- `generation` 统计成功接入的代次。`frames` 统计送进处理链的输入步。`samples` 统计已由虚拟输出桥接受的新六轴样本。`reports` 包括归零报告。计数不等同于游戏已经消费。
- 所有字符串均为借用值，跨调用保存请先复制。接口调用不会将 C++ 异常抛给 C 客户端。
- 正常退出前停止并确认锁已释放。进程崩溃、物理拔除和驱动永久拒绝写入无法保证末次命令送达。若显式启用了 HidHide 且恢复日志仍在，先按项目既有恢复流程核查实际状态。

## 公开设备预览接口

见 [sources.h](include/freeinput/sources.h) 和 [.NET 示例](dotnet/SourceClient.cs)。枚举、预览、正式接管和重连使用同一个不透明 key。旧 Orbit 已保存的 `pad-` 标识仍有效。准备接口接受早期 SDK 的原始标识。身份重复时拒绝接管。

1. 用 `fi_sources_scan_v1` 获取不可变快照，`fi_sources_list_v1` 返回借用的 UTF-8 JSON 数组。与运行库枚举共享字段，包括能力、按钮顺序、端口和布局签名。
2. 用 `fi_sources_open_v1(scan,key)` 打开来源。流持有自己的引用。扫描结果用完即调用 `fi_sources_free_v1`。预览读取返回空串表示暂时无数据，空指针表示设备丢失或错误。
3. 需要按序读报告时先检查 `fi_sources_arm_v1` 返回成功，再从一个消费者调用 `fi_sources_poll_v1`。时间单位为纳秒，角速度为 rad/s，加速度为 m/s²。分离消费预览与报告，不要从两条队列重复计算同一输入。
4. 停止轮询后解除订阅并关闭流。启动同一设备的运行会话前交回预览读取权。运行中可通过 `FI_MONITOR` 从同一读取器取得界面帧。结束时先停止并确认释放，再关闭会话。
