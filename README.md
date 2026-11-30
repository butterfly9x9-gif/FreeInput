# FreeInput · Mapper v0.3 Test

Free to use · 免费使用。Free to modify · 开源、自由修改。Free to play · 自由游玩。

由 **SHUxBUTTERFLY** 与 FreeInput 贡献者开发。自有代码采用 [MIT 许可证](LICENSE)；第三方组件保留各自许可与署名。

项目仓库：[butterfly9x9-gif/FreeInput](https://github.com/butterfly9x9-gif/FreeInput)。目前为私有预发布仓库。

这是 Windows x64 测试版；当前工作台、基础映射、空间瞄准和触摸板编辑交互沿用最后使用版本。


## 使用

运行包可直接双击 **FreeInput.exe**，也可使用中文安装包建立桌面／开始菜单入口，不经过命令窗口。默认入口会请求映射所需的管理员权限；只编辑配置可使用开始菜单“普通权限编辑”。当前仍为未签名测试版，安装与升级范围见 [安装及版本恢复](docs/INSTALLATION.md)。输出支持 Xbox 360、Xbox One、Switch Pro、DualSense Edge、DualShock 4、Switch 2 Pro、无；各目标以实际接收软件能力为准。

角度校准插件为实验·未完成，继续暂停，不随首版运行包或公开源码导出分发。

选择实体来源，编辑映射，默认自动保存并编译；点击应用后更新运行会话。设置里可以关闭自动保存。输入监看可以独立工作；输出须运行会话。停止或关闭窗口会走会话清理路径。个人 Profile 继续保存在 `%APPDATA%/MapperFrontendV02/Profiles`；现有配置不会因本轮版本号修改而迁移。

HidHide 是系统安装的独立驱动/工具，不是便携包内自带驱动。程序检查明确配置、注册表安装位置及常见安装根，并在会话中使用对应工具；非默认安装路径不会仅因目录不同被忽略。虚拟输出同样依赖已部署的 HIDMaestro 驱动。构建不会偷偷安装或更新系统驱动。

首次使用可到 **诊断 → 运行环境** 检查 HidHide、权限、驱动包版本、待重启变更和恢复记录。支持绑定 HidHide 安装位置和校验安装器下载，以及分别确认基础虚拟输出部署、复合组件部署与中立设备自检。详细范围见 [环境准备说明](docs/ENVIRONMENT_SETUP.md)。

旧 UI 原型、个人实测和历史设计已归档到源码目录之外，不属于产品、构建依赖或公开源码。

## 构建

唯一完整构建入口：`tools/build.ps1`。需要 Windows、PowerShell 7、Visual Studio C++/Windows SDK、CMake ≥3.24、.NET 10、Node/npm、Python 3、Git；前端和 Host 按 lock 文件恢复依赖。HIDMaestro SDK 源码/正式程序集及许可证固定在 `third_party/hidmaestro203`。

```powershell
./tools/build.ps1 -BuildDirectory build/v03 -CMake <cmake.exe> -Dotnet <dotnet.exe> -Node <node.exe>
```

构建目录必须不存在，不能覆盖旧包。脚本从当前源码构建 Portable/Windows 的 Debug/Release，运行测试，编译 NativeAOT Bridge 与自包含 Host，再生成生产前端、完整性登记及唯一入口。`-SkipTests` 仅供开发，不能用于基线验收。原生构建中断且尚未进入运行包生成阶段时，可对同一目录使用 `-ResumeNativeBuild`；它会重新构建并重跑所有测试，拒绝覆盖已有发布目录。

生产 bundle 不包含模拟工作区入口；UI 自动化专用资源使用 `vite build --mode verification` 生成到独立验证目录，不能混入正式产物。所有发货 PowerShell 脚本经 `frontend/prepare-stage-scripts.ps1` 处理 UTF-8 BOM 并用 Windows PowerShell 5.1 完整解析/健康检查，然后登记哈希。

安装包由 `tools/build-installer.ps1` 从已经通过完整性校验的运行包生成；使用固定版本 Inno Setup 编译器和中文翻译，具体参数、来源及验收步骤见 [安装构建](docs/INSTALLATION.md)。安装工具不会自动部署驱动。

只构建 Portable 库时可以关闭 `MAPPER_BUILD_WINDOWS_PLATFORM`。本轮 Portable 构建在 Windows 上完成，不代表其他操作系统实机验证。

标准包使用电脑上共用的 WebView2 Evergreen Runtime；首次缺少时提供微软下载及重新检测引导。.NET 随包，无需全局安装。若需要独立固定浏览器版本，可额外传入 `-WebViewRuntime dependencies/WebView2`，生成体积更大的独立环境包。WebView2 的离线安装和组件处理策略见 [安装及版本恢复](docs/INSTALLATION.md)。

## 开发与验证

- `docs/ARCHITECTURE.md`：递归职责、依赖和生命周期规范。
- `docs/FEATURE_CONTRACTS.md`：现有功能、数学单位、兼容和新滤波量尺。
- `docs/CAPABILITIES.md`：已实现/实验/验证范围。

不要用 UI 测试或报告字节测试代替游戏验收；不要把入队成功称为已被游戏消费。修改设备可见性或驱动前需取得授权。




### Controller-family input adapters
GameSir 8K and Flydigi USB/receiver translation, including legacy generic channels and Apex 2 layout: [scope, evidence and limits](docs/CONTROLLER_FAMILIES.md). SDL is a reference only; the adapters emit portable standard HID descriptions/reports. See [source notices](third_party/controller_protocols/README.md).

## 发布与独立复用

- [发布收口与内容边界](docs/RELEASE_READINESS.md)
- [空间算法公式、文件位置与署名](docs/SPATIAL_AIM.md)
- [独立输入翻译与空间投影 SDK](sdk/README.md)

公开源码使用 tools/export-source.ps1 导出到新的外部目录，不直接打包整个工作区或推送未经审计的 Git 历史。
