# FreeInput 第二版重构 · P6 客户端接入

## 调用方向

Orbit 是编辑和运行 SDK 的一个客户端。其他宿主可直接通过 [编辑和回放接口](../sdk/mapping/README.md) 与 [Windows 运行接口](../sdk/runtime/README.md) 工作。原生运行时只接收显式传入的文档、设备身份和本次权限。它不加载 WebView、页面资源或用户目录中的编辑器状态。

| 路径 | 客户端负责 | 原生模块负责 |
| --- | --- | --- |
| 加载 | [WorkspaceClient](../frontend/Orbit/Mapping/WorkspaceClient.cs) 选择存储目录，首次打开时读取旧版快照 | [事务](../src/config/workspace/transaction.cpp) 加锁、恢复、校验版本，返回供执行的文档及编辑视图 |
| 编辑 | [草稿](../frontend/Orbit/Web/workspace-draft.js) 保留原有控件的对象引用，比较只读快照，按修订号提交变化 | 事务核对版本、处理命令、历史、唯一性及补齐。预览不发布文件 |
| 多操作 | [操作编辑器](../frontend/Orbit/Web/operation-editor.js) 记录操作与子项身份，[仪表写入](../frontend/Orbit/Web/gyro/parameter-editor.js) 处理交互单位和推子联动 | [编辑视图](../src/config/workspace/projection.cpp) 转换实例、子项及历史模板。共用值冲突时拒绝整笔变更 |
| 启动前检查 | [DesktopPlan](../frontend/Orbit/Mapping/DesktopPlan.cs) 把结果转为现有提示和试运行通道 | 原生编译器识别物理端口、处理器、可运行行为、目标和拒绝原因 |
| 试运行 | [RecordingHost](../frontend/Orbit/RecordingHost.cs) 转发测试手势、实际观测与唤醒 | [Recorder](../src/app/mapping_trace.cpp) 合成测试报告并复用执行会话，返回逻辑事件，不打开输出 |
| 启停 | [LiveOutput](../frontend/Orbit/LiveOutput.cs) 校验版本，征得虚拟设备授权，交还设备读取权并同步前后台状态 | [运行库](../src/platform/windows/live/runtime.cpp) 重验设备和计划，处理重连、暂停、输出与停止释放 |

### 共享与隔离

- 同一陀螺仪可以独立驱动四元数瞄准和姿态偏头。姿态左右两方向共用本次姿态的整形，各自保留触发阈值。普通按压与长按共享按压策略，持续时间留在各自子项。摇杆区域共享该次操作的整形，轴范围各自保留起止值。
- 已有明确实例引用的配置保留原身份。旧数据没有实例时保留独立语义。历史记录保存操作模板，修改共享整形时同步同一实例的最新模板，已归档选项保留原值。
- 工作区的 `document` 用于持久化、检查与执行。客户端仅编辑 `editor` 副本。现有 WebView 中的 `db` 指向可编辑草稿，不能直接写文件。提交进行中仍可继续编辑。响应只合并尚未被新操作修改的字段。陀螺仪消息带行为身份和编辑会话序号，换页、关闭前等待最后的仪表写入。
- 导入表、快速录入和手柄转换由原生命令执行。前端仍管理选区、录入提示、未提交操作和原有批量撤销体验。纯浏览器演示保留本地存储。

### 运行与兼容边界

配置修改自动保存。点击或向左推入「启动映射」后，客户端等候最后一笔编辑提交，再按后端确认的计划版本请求启动。无可执行行为、无匹配输入设备或未同意虚拟设备授权时不启动。试运行只做本地回放。

启动成功后原生会话接管输入。暂停或运行状态点亮芯片，等待重连时熄灯，仍可停止。切回窗口自动暂停，切出后恢复。点击或向右拔出「停止映射」会释放输出，改变执行计划也会停止旧会话。界面预览和有序采样各用一条队列。关闭失败时保留句柄重试，释放完成后才交回设备。

本阶段不迁移触摸板语义。绑定触摸板输入或虚拟触摸板输出时，兼容适配器（`TouchCompatibility.cs`，已在 [P7](REFACTOR-P7.zh-CN.md) 退出生产路径） 负责整份配置的试运行和实际输出，防止两个执行器同时接管设备。其他配置遇到原生错误时直接报告。独立 SDK 对触摸板仍报告 `touch-deferred`，不自动推断这类配置的触摸板候选。纯浏览器演示与兼容适配器仍有旧代码，后续分开处理。

## 备份与回退

1. 旧 Orbit 读取 `%LOCALAPPDATA%\FreeInput\Orbit\workspace.json` 及其备份。新客户端仅在原生目录尚无工作区时读取一次旧快照，首次提交建立独立修订号。
2. 新数据位于 `%LOCALAPPDATA%\FreeInput\Orbit\Native\`，备份时在停止并退出后保留整个目录，包含主文件、备份和恢复计数。文件损坏时按原生恢复规则处理。
3. 用下面的命令导出包含当前文档、未决项和诊断的 JSON，不含事务日志。重建新工作区时把其中的 `document` 交给首次事务。需要保留回退日志时使用完整目录备份。

```powershell
$folder = Join-Path $env:LOCALAPPDATA 'FreeInput/Orbit/Native'
& ./build/refactor-p6/sdk/mapping/Release/freeinput_replay.exe --export $folder |
    Set-Content -LiteralPath ./orbit-export.json -Encoding utf8
```

回退时先确认停止和释放，退出客户端，再一起切回旧程序、配套库和旧目录。两边启动后各自保存。旧程序不会读取新工作区，回退不会自动把后续变更带回旧格式。

## 验证入口

- `python -B tools/check-architecture.py` 检查依赖层次、客户端 SDK 边界和触摸板兼容入口。
- `tools/build-mapping.ps1` 在新目录构建桌面端。OCR 默认随包分发，本机构建缓存可用 [prepare.ps1](../frontend/Orbit/Capture/prepare.ps1) 准备。详见 [P7 交付](REFACTOR-P7.zh-CN.md)。
- [接口回归](../sdk/mapping/tests/client.py) 对照 CLI、编辑器、逐帧响应、设备能力、共用操作的修改与撤销。运行 [草稿回归](../tests/Orbit/drafts.cjs) 检查连续编辑、重排及仪表联动。
- 桌面程序使用 `--version mapping --self-test --diagnostics <独立目录>/check.json`。默认隔离配置，无实体接管。设置 `FREEINPUT_TEST_OCR` 为按键表样图可额外验证本机 OCR。实机拔插、游戏接收、驱动及反馈需要单独在目标环境验证。
