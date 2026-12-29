# FreeInput Orbit · 安装、升级与恢复

[中文上手](START-HERE.zh-CN.md) · [English quick start](START-HERE.md) · [V1 安装存档](INSTALLATION-V1.md)

## 安装前

- 使用 Windows x64。完整包自带 .NET 与离线 OCR，另需 [Microsoft Edge WebView2 Evergreen Runtime](https://developer.microsoft.com/microsoft-edge/webview2/)。离线电脑可提前准备 x64 独立安装器。
- 0.2.0 安装包未签名。请核实来源与发布方提供的校验值。使用 `Get-FileHash -Algorithm SHA256 -LiteralPath '安装器文件路径'`，与同一构建的 `SHA256SUMS.txt` 比较。有差异时停止安装。
- 如果已使用旧版，先停止映射、确认设备已释放、退出程序，再备份[个人数据](DATA-AND-PRIVACY.md)。0.1 的 `%APPDATA%\MapperFrontendV02\Profiles` 也请单独保留。

## 选择入口

| 使用场景 | 操作 |
|---|---|
| 安装版 | 运行 `FreeInput-<构建编号>-Setup-x64.exe`，从开始菜单启动 FreeInput。安装结束不会自动映射或安装驱动。 |
| 便携版 | 将整份 `portable` 解压到独立目录，运行 `FreeInput.exe`。保留相邻的 DLL、Web、profiles、Capture、output-setup、docs 和 licenses 等全部目录。 |
| 普通权限编辑 | 开始菜单选择「普通权限编辑」，或在程序根目录运行 `.\FreeInput.exe --standard`。 |
| 升级后临时退回 | 使用「启动上一版本」快捷方式。命令行选项为 `--previous`，仅编辑可用 `--previous-standard`。须已安装过另一份可用版本。 |

默认入口请求管理员权限。用其他账户批准 UAC 时，程序读取该账户的个人数据。编辑用的账户与测试用的账户应核对一致。

## 首次接入与恢复

1. 核对设备、配置以及映射两端。点设置，检查「启动映射时隐藏实体手柄（HidHide）」和「诊断 → 驱动管理」。按需要选择安装或修复，留意重启提示。
2. 点击「启动映射」，阅读本次可用行为、跳过项和设备变更。虚拟输出组件可能安装或更新驱动并配置 GameInput。若本次未启用隐藏，游戏可能同时看到实体和虚拟输入。
3. 返回设置前先停止映射，尤其在维护驱动、升级或卸载之前。出现「重试释放」时先重试并检查诊断。异常退出后若提示待恢复，请在驱动管理中打开配置工具，核对设备和应用名单，再按提示归档。不要直接删除隐藏记录。
4. 需要分享配置时，可在配置库里导出 JSON。要完整回退，请保留整个工作区备份。先备份试用期间的改动，再在程序完全退出后恢复同一时期的工作区和程序。

## 版本目录与卸载

安装版默认位于 `%ProgramFiles%\FreeInput`。根目录 `FreeInput.exe` 通过 `versions.ini` 选择 `versions\<构建编号>\` 中的主程序。Orbit 使用 `FreeInput.Orbit.exe`，旧版使用 `Mapper.Frontend.exe`。每个版本独占目录。不能将两种主程序放在同一版本目录中。

安装器逐文件核对摘要，通过后才更新版本指针。失败时旧指针保留，磁盘上可能留有未启用文件。重复安装同一构建保留原回退记录。回退快捷方式只选择程序版本。卸载保留个人数据和共用驱动。

## English

Check the installer against its matching `SHA256SUMS.txt` with PowerShell `Get-FileHash`. This preview is unsigned. Install WebView2 Evergreen on Windows x64. Keep portable builds in separate folders and use `FreeInput.exe`. For editing, use `--standard`. The installed launcher can open the retained build with `--previous` or `--previous-standard`. Each build uses one host in its own version directory.

Stop and exit before upgrading or working on drivers. Back up the complete workspace and legacy profiles first. Going back to an earlier executable does not restore older data. Uninstall keeps personal files and shared drivers. See [data and recovery](DATA-AND-PRIVACY.md) and [build instructions](BUILDING.md).
