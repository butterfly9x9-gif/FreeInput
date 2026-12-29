# Building FreeInput / 构建 FreeInput · V1 / 0.1

[Orbit](../README.zh-CN.md) · **Legacy / 旧版存档**

These instructions are for developers. Players can use the installer in [Releases](https://github.com/butterfly9x9-gif/FreeInput/releases).

以下为开发者构建说明；普通玩家可直接使用 Releases 安装包。

## Requirements / 依赖

- Windows x64, PowerShell 7;
- Visual Studio C++ tools and Windows SDK;
- CMake 3.24+, .NET 10 SDK, Node.js/npm, Python 3, Git.

Frontend and Host dependencies are restored from lock files. The pinned HIDMaestro SDK sources, assemblies, and licenses are under `third_party/hidmaestro203`.

前端和 Host 按 lock 文件恢复依赖。HIDMaestro SDK 的固定源码、程序集和许可证位于上述目录。

## Complete build / 完整构建

From the repository root / 在仓库根目录运行：

```powershell
./tools/build.ps1 -BuildDirectory build/public-preview -CMake <cmake.exe> -Dotnet <dotnet.exe> -Node <node.exe>
```

Replace the placeholders with the corresponding executable paths. Use a new build directory; the build does not overwrite an existing release. This runs native Debug/Release tests, builds the NativeAOT bridge and self-contained Host, builds the production frontend, and creates integrity manifests and the application entry point.

将占位符替换为对应工具路径。使用新的构建目录；脚本不会覆盖已有发布目录。完整流程包括原生 Debug/Release 测试、NativeAOT Bridge、自包含 Host、生产前端和完整性登记。

`-SkipTests` is for development only. `-ResumeNativeBuild` can resume an interrupted native build before release staging has started; it rebuilds and reruns the tests. Verification-only frontend resources are built separately with `vite build --mode verification` and must not ship in the production bundle.

`-SkipTests` 仅供开发。原生构建中断、尚未进入发布阶段时，可用 `-ResumeNativeBuild` 恢复并重跑测试。验证页面必须与生产页面分开。

The standard package uses shared WebView2 Evergreen. A fixed browser runtime can optionally be supplied with `-WebViewRuntime <runtime-directory>`. .NET is bundled; building does not install system drivers.

标准包使用共享 WebView2 Evergreen；可通过上述参数选择固定浏览器版本。.NET 随包，构建不安装系统驱动。

## Packaging / 打包

`tools/build-installer.ps1` creates the installer from a verified runtime package. See [installation and version recovery](INSTALLATION-V1.md) for pinned installer tooling and commands.

安装包从通过校验的运行包生成，工具版本及命令见上述文档。

Useful checks / 常用检查：

```powershell
./tools/check-source-hygiene.ps1
./tools/verify-release.ps1 -Package <runtime-package-directory>
```

Public source exports use `tools/export-source.ps1 -Destination <new-external-directory>`. They exclude private profiles, captures, archived UI prototypes, downloaded toolchains, and the paused calibration plugin. Do not publish the whole development workspace or its unaudited Git history.

公开源码通过导出工具生成，排除个人配置、实测记录、旧 UI、下载工具链和暂停的校准插件；不要直接发布整个开发工作区或未审查的历史。

## Standalone modules / 独立模块

- [FreeHid](https://github.com/butterfly9x9-gif/FreeHid): input-protocol translation / 输入协议翻译。
- [Spatial aiming](SPATIAL_AIM.md): independent projection functions, mathematical contracts, and attribution / 独立空间投影、数学约定与署名。
- [SDK overview](../sdk/README.md): export and integration details / 导出与接入细节。

Portable builds may disable `MAPPER_BUILD_WINDOWS_PLATFORM`. A portable build on Windows does not establish hardware support on other operating systems.

仅构建可移植库时可以关闭上述选项，但在 Windows 编译通过不代表其他系统实机验证通过。
