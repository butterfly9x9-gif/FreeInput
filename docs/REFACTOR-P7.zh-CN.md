# P7 交付与验收

本轮交付 Windows x64 候选版本。正式发布仍需真机和驱动验收。P6 桌面包、源码与配置快照分开保留。

## 数据流与所有权

|环节|负责模块|边界|
|---|---|---|
|枚举和预览|[运行库设备接口](../sdk/runtime/include/freeinput/sources.h)|后端统一生成设备标识、签名、按键顺序和端口。按快照中的 key 打开，拒绝歧义设备|
|编辑|[工作区事务](../src/config/workspace/transaction.cpp)|C++ 负责配置、历史参数、唯一性和补齐。宿主只传递草稿或命令，读取结果和版本|
|验证与试运行|[公开映射接口](../sdk/mapping/include/freeinput/mapping.h)|编辑时仅说明计划。启动时创建可回放的会话。开始真实输出前重新核对设备和计划，防止接管已变化的设备|
|实时运行|[会话与交付](../src/app/live)|按设备报告驱动，通过独立处理器推进操作状态。物理摇杆和触摸处理各自独立，区域判定仅依赖数据和规则|
|实际输出|[Windows 适配器](../src/platform/windows/live)|C++ 负责交付、重连、暂停和清理。虚拟设备由固定版本的 NativeAOT 协议桥接入。只使用键鼠时无需打开该桥|
|混合触摸板|[区域读取](../src/config/orbit/surface.cpp)、[接触处理](../src/core/touch/contact.cpp)、[执行订阅](../src/core/execution/inputs.cpp)|一个区域只有一个类型。触摸与实体按压按手势区分槽位，滑动按方向订阅。区域摇杆和相对移动在区域内共享一次采样，各个范围独立判定|
|仪表|[观察会话](../src/app/mapping_trace.cpp)|桌面陀螺仪仪表使用没有输出目标的私有处理实例。参数编辑不改变运行中的会话|
|旧版|[V1 构建入口](../tools/build.ps1)|旧前端、旧服务和旧启动方式单独构建。新版复用的图标、设备环境检查与描述符放在 [shared](../frontend/shared)|

新版常规路径不需要原有 `BehaviorMapping.dll`、`FreeInput.Windows.Behavior.dll` 或 `freeinput_sources.dll`。移除了桌面专用的 `fi_pad_*` 测试入口。诊断报告的 `executor` 记录最近一份配置选择的路径，实际是否启动以会话状态为准。

**运行边界**　旧版触摸执行模块和 `freeinput_behavior.dll` 只参与离线对照。包检查禁止它们进入新版桌面目录。开发用的独立浏览器页面可以离线演示，实际桌面陀螺仪预览通过公开 SDK 计算。表格导入和快速映射的撤销由原生事务日志执行。

## 构建

在 Windows x64 使用 PowerShell 7、VS C++ 工具链、CMake、.NET 10 SDK、Python 和 Node。使用新目录，安装 WebView2 Runtime。使用本地 GameInput 缓存时向脚本传入 `-GameInputDirectory`。桌面端的虚拟设备桥使用仓库固定的 HIDMaestro 2.0.3 源包和程序集。

```powershell
# 新版桌面默认打包离线 OCR。可传 -OcrRuntime 复用已准备好的构建缓存。
./tools/build.ps1 -Mapping -BuildDirectory build/orbit-full
& ./build/orbit-full/standalone/FreeInput.Orbit.exe

# 旧版 V1，依赖要求见 docs/BUILDING-V1.md
./tools/build.ps1 -BuildDirectory build/v1-separate
```

构建时用标准 Windows x64 CPython 准备依赖，首次构建需要可用的 pip 软件源或本地缓存。可先运行 [prepare.ps1](../frontend/Orbit/Capture/prepare.ps1)，再在构建时传入 `-OcrRuntime build/orbit-devices/Release/ocr-runtime.json`。该文件仅供构建机使用。只分发完整 standalone 目录，保留 Capture/Runtime 内的解释器、模型、依赖和许可文件。运行识别无需安装 Python，也无需联网。需要不含 OCR 的精简包时显式传入 `-WithoutOcr`，执行包检查时相应传入 `--without-ocr`。

[触点归属回归样本](../sdk/mapping/tests/contact-ownership.json)由桌面预览、原生回放和流式客户端共用。每个连续区域独立保持控制指，抬起或按“区域外停止”退出后由最早被接纳的手指接管，同帧按 ID 排序。任意落点与相对速度在交接时重新建立基准。自定义起步范围按该手指原始落点判定。滑动方向仍逐指识别。

### 独立后端

从不含 `frontend` 的源码目录也可以使用以下流程。示例只做回放和检查。虚拟设备授权、协议桥与驱动安装独立于该流程。

```powershell
cmake -S . -B build/backend -A x64 -DFI_TEST_LIVE=ON -DBUILD_TESTING=ON -DFI_TEST_DOTNET="$((Get-Command dotnet).Source)"
cmake --build build/backend --config Release --parallel 6
ctest --test-dir build/backend -C Release --output-on-failure
cmake --install build/backend --config Release --prefix build/sdk
& ./build/sdk/bin/freeinput_replay.exe
& ./build/sdk/bin/freeinput_inspect.exe --sources
```

独立编辑与回放用 [映射 SDK](../sdk/mapping/README.md)。运行库生命周期、权限、设备预览和虚拟设备依赖见 [Windows SDK](../sdk/runtime/README.md)。独立 SDK 不随附驱动和用户配置。

## 迁移与回退

1. 停止映射，确认已释放并退出程序。备份旧版 `%LOCALAPPDATA%/FreeInput/Orbit/workspace.json` 和 `.bak`。若已使用 P6，同时备份整个 `Native` 目录，包括备份与版本计数。设备驱动与信任设置保持原状。
2. 优先读取 `Native`。仅当原生工作区尚未创建时，尝试从旧文件导入。旧文件损坏可读备份，未知版本或两份损坏时拒绝覆盖。首次正式保存才初始化原生修订号。P6 和 P7 共享原生格式，回退时需同时考虑工作区版本。
3. 只读导入会保留已有标识和未知扩展字段，核对行为、配置、绑定、历史变体、区域和成员数，转换旧鼠标视角垂直倍率。重复或缺失的触摸区域引用列出位置和匹配数，保留板面原文。若需逐项核对，按 SDK 的 `import` 用法查看报告。无法唯一解析的区域保留诊断，避免将失效引用变成整板输入。
4. 回退时停止并退出，另存试用期间的新配置，然后从同一备份还原完整程序和配套配置目录。在独立目录运行自测确认。避免将不同版本的 DLL 混放或让两个程序同时接管设备。

## 回归与运行边界

- 在 [桌面自测](../frontend/Orbit/mapping-test.js) 中，通过编辑器建立含六份配置、七个当前行为的工作区，写入隔离目录。将编辑器结果以 `view: "editor"` 提交给原生工作区，得到[回归样本](../sdk/mapping/tests/fixtures/mixed-orbit.json)。只含自测数据。
- [公开接口测试](../sdk/mapping/tests/execution.py) 对照批量回放与逐帧调用，检查移除触摸板后其余输出不变、同一触点在不同速度区域间切换、两个触点换序、换段、停止和撤销。桌面 [C# 适配器测试](../tests/SurfaceCompatibility/Program.cs) 也直接读取这份配置。
- 无注入试运行中，模拟按键已经松开、仅剩松开脉冲时，窗口失焦不提前结束计时。仍有真实输入、保持状态、明确释放、断开和关窗仍走重置路径。日志包含原因、段号、时刻与原截止时间。此前那次提前释放没有这些现场数据，不能追认唯一原因。
- 固定频率输出按实际出队时间推进原有节拍。用可控时钟复现就绪检查和出队之间线程被抢占的情况，回归测试见 [OutputRuntime](../tests/output/output_runtime_tests.cpp)。
- 运行 `python -B tools/check-architecture.py` 检查依赖，使用 `python -B tools/check-mapping-package.py build/orbit-full/standalone` 检查发布目录。`python -B tests/live/catalog.py build/orbit-full/standalone` 仅读取五种描述符。桌面离线自测用 `--version mapping --self-test --diagnostics <独立目录>/check.json`，不设置 `FREEINPUT_TEST_CONTROLLER`。
- 离线验证不覆盖 USB、蓝牙实体断开重连、驱动提交、真实游戏接收与释放、反馈、安装器、同设备性能或不同游戏字体 OCR。发布前仍应在目标环境验证。

### 混合配置跨模块复核

- 通过桌面自测生成 `mixed-orbit.json`，运行 `python -B sdk/mapping/tests/boundaries.py <映射库> <回放程序> --editor <导出文件> -v`。省略最后的导出选项时使用已入库的六配置样本。测试同时检查公开编辑接口、历史、补齐、撤销、回放与逐帧输出。当前板面解析同一操作引用后再做设备转换，组合成员缺失时必须先预览确认。
- [Windows 流测试](../tests/live/windows.cpp) 覆盖快速滑动、同包多次 IMU 测量、非传感器帧和积压中断。[宿主测试](../tests/SurfaceCompatibility/Program.cs) 验证分批读取顺序及释放失败后保留原句柄。桌面端每轮最多尝试关闭四次，间隔 250 毫秒。持续失败时禁止接管下一台设备，保留窗口供重试。
- [构建依赖检查](../tools/upstream/check_dependencies.cmake) 遍历 Windows 运行库的链接依赖。旧配置的编译计划转换只由命令行程序编入。关闭窗口、设备热插拔、游戏内反馈及驱动安装需要另行实机验证。

### 跨边界验收条件

- 连接切换、传感器换段、手动试按有独立的时序。手动试按后收到第一份设备报告，或者传感器从零重新计时，均须保留正在进行的松开脉冲和触摸长按。改变连接段或显式停止须立即释放。两个操作同时按住同一输出时，最后一个操作结束才释放。
- [工作区](../sdk/mapping/README.md)返回的待选项按修订号、行为、侧、端口和序号确认。检查当前板面解析后的参数、外观相同的不同实例、旧修订拒绝和连续拖动跨越撤销日志容量后的历史。独立映射保持独立，同一操作的不同槽位只同步公共参数。
- 暂停时允许恢复监看，只有显式恢复后才运行映射。模拟关闭时分别注入归零、控制器、上下文和跟踪文件的失败，验证失败后保留所有权，重试只执行未成功的步骤。驱动报告未知槽位时不得宣告成功。
- 用同一次桌面导出分别测试桌面包内的映射库和移除前端源码后独立构建的 SDK。比对原生批量回放、逐帧预览及独立命令行的完整输出事件，包含时间、端口、按下状态和数值。最后一次重复停止必须无事件。
