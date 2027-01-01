# Orbit 候选包

在 Windows x64 使用 PowerShell 7、VS C++、CMake、.NET 10 SDK、Python 和 Node。安装 Edge 和 WebView2，确保 Node 能解析 playwright。原生桥、离线 OCR 和 GameInput 的依赖按 [P7 构建说明](REFACTOR-P7.zh-CN.md) 准备。使用全新的仓库外短路径。下方以 0.2.1 为例。准备依赖见[构建说明](BUILDING.md)。

```powershell
./tools/release-mapping.ps1 -Destination X:/fi-rc -Version 0.2.1
./tools/verify-release.ps1 -Package X:/fi-rc/portable
```

先用 `dotnet --list-sdks` 确认默认命令可见 .NET 10 SDK。若系统仅有运行时，用 `-Dotnet` 指向独立 SDK 的 `dotnet.exe`。可传 `-CMake`、`-GameInputDirectory` 和 `-OcrRuntime` 复用本地工具及依赖缓存。需要安装包时，同时提供 -Compiler 和 -ChineseMessages，采用现有固定哈希的 Inno Setup 6.7.4 和中文翻译。安装回归用独立的普通用户测试包验证旧版升级、新版入口、回滚、修复和卸载。生产安装器只编译，不自动启动。普通版构建和独立 SDK 不要求安装器。

- source 保留经过筛选的完整源码快照和 SOURCE-MANIFEST.json，包含未提交的新模块，排除个人数据、Git 历史和构建产物。发布时一并保存这份源码。在空目录恢复后可用 python -B tools/orbit-release.py source . 复核它的文件集合和摘要。
- work 仅用于编译和测试。发布脚本在快照副本上重建，执行原生、SDK、桌面混合配置、历史选择、离线 OCR 和虚拟设备描述符等回归。任一失败都不交付候选目录。
- portable 为独立运行目录。FreeInput.exe 根据目标版本启动 Orbit，旧版回滚仍能启动 Mapper.Frontend.exe。FreeInput.Orbit.exe 可按当前权限直接运行。RELEASE.json 记录源清单摘要和每个文件的 SHA-256，用于完整性校验。setup 保存可选安装器与校验值。
- 旧版 tools/build.ps1 与新版开发工具 tools/build-mapping.ps1 仍可单独使用。正式候选以 ORBIT_CANDIDATE_READY 和该目录复验通过为准。不要混合两个版本的文件。

## 带安装器构建

```powershell
# 指向已准备好的固定版本工具，使用与便携包示例不同的新目录
./tools/release-mapping.ps1 -Destination X:/fi-setup-rc -Version 0.2.1 -Compiler $iscc -ChineseMessages $isl
python -B X:/fi-setup-rc/source/tools/orbit-release.py source X:/fi-setup-rc/source
./tools/verify-release.ps1 -Package X:/fi-setup-rc/portable
```

下列构建依赖只供发布机使用。

- [Inno Setup 6.7.4 官方发布](https://github.com/jrsoftware/issrc/releases/tag/is-6_7_4)：官方安装器 SHA-256 `A549929319F9120716677C685535CA4671E4B937B5FDC87E2585F32D8EB30E8C`；签名发布者 Pyrsys B.V.。可以提取编译器目录使用，不需要在玩家电脑安装它。
- ISCC.exe SHA-256 `F02FA0E5F237B47D7ED1EDAE9B991866EC94FE02AF61EB6A73E94F92FE8E0604`。编译器其他文件须来自同一经签名及摘要验证的官方包，不从不明来源混装。
- [官方源码中的简体中文翻译](https://github.com/jrsoftware/issrc/blob/is-6_7_4/Files/Languages/Unofficial/ChineseSimplified.isl)，SHA-256 `7D544B9BB1D142CFA11F2E5D3CC8ABE2E55F8E066C5124E3772675AA236E1278`，保留原作者说明。

## 文档与许可

[上手指南](START-HERE.zh-CN.md)、[英文指南](START-HERE.md)、[数据说明](DATA-AND-PRIVACY.md)、[版本说明](RELEASE_02.md)和[第三方索引](THIRD_PARTY.md)随运行包及安装版提供。维护新版本时同步核对说明、版本号和发布脚本的随包文件列表。安装前说明由 `frontend/installer/ORBIT-INFO.txt` 提供。

- 先核对 `licenses/managed/inventory.json`。离线 OCR 清单由 `tools/stage-orbit-docs.py` 从实际打包的 wheel 元数据生成，位置为 `licenses/ocr.json`。检查列出的许可路径和 `licenses/rapidocr/` 下的署名、原文及模型摘要。
- 更新 OCR 时重新对照[包来源与模型说明](../third_party/rapidocr/README.md)。核实模型权利人、版本、转换来源及附随声明后，再更新模型清单。模型增减或内容变化都会中断打包。
- 工程开发构建的 `standalone` 供开发测试使用。只从正式候选的 `portable` 和 `setup` 选取对外文件。安装器与便携版均来自同一份已封存的运行包。
- 源码清单摘要应与运行包 `source_manifest_sha256` 相同。安装器 `INSTALLER.json` 的 `runtime_release_sha256` 必须与 `portable/RELEASE.json` 文件摘要一致。`installer_sha256` 和 `SHA256SUMS.txt` 必须与最终安装器相符。

## 待发布文件

1. 运行包完整压缩，保留 docs、licenses 和 RELEASE.json。安装器另附 `Inno-Setup-LICENSE.txt`、`SHA256SUMS.txt` 和 `INSTALLER.json`。
2. 按需提供核验过的 `source` 快照和清单。源码、便携包另行压缩后，对最终压缩文件计算校验值。不要发布 `work`、`tests`、`compiler-input`、个人数据或构建日志。
3. 更新说明见 [0.2.1](RELEASE_02.md)。实际放行前填写[本轮检查表](RELEASE_READINESS.md)。签名或内容改动会改变摘要，应按顺序重建并验证关联文件。候选包脚本不签名、不上传。

## 应用内更新发布

1. 使用三段版本号构建带安装器的候选包。测试版额外传 `-Preview 1`，同一目标版本每次递增，标签形如 `v0.2.2-beta.1`。正式版省略该参数，标签形如 `v0.2.2`。同号正式版优先于测试版。已发标签及其附件请勿覆盖。
2. 正式仓库的公钥位于 `frontend/updates/publisher.txt`。签名私钥位于发布机当前用户的 `~/.freeinput-signing/updates-v1.dpapi`，用 Windows 当前用户保护，不随源码或程序分发。请用 PowerShell 7 执行 `./tools/update-key.ps1 -ExportBackup '离线盘上的新文件路径'`，用独立强口令加密并离线保存。换机后在同一源码中执行 `-ImportBackup` 恢复。不要重新生成或替换已发行客户端信任的密钥。此签名认证更新清单，Windows 安装器代码签名需另行管理。
3. 放行检查通过后，运行 `./tools/prepare-update.ps1 -Candidate X:/fi-setup-rc -NotesFile X:/release-notes.txt`。它复验源码、运行包、安装器，生成便携 ZIP、安装器及其说明、签名清单 FreeInput-update.json。默认仅输出本地目录。生成后自动用客户端公钥验证两个附件，试装便携包并执行只读启动检查和回退。可以用 `-Dotnet` 指定 SDK 路径。发行说明用纯文本，最多 8192 字符。
4. 在 GitHub 新建草稿，附上生成目录内的全部文件。测试标签勾选预发布，正式标签设为最新正式版。也可以在上一步显式附加 `-Publish -Target <已推送的完整提交号>`，使用已登录的 gh 创建草稿（可用 `-GitHubCli` 指定路径），上传全部附件后发布。请先核对提交与候选源码一致。普通推送不会触发更新。
5. 首次发布该机制时，旧用户仍需手动更新一次。客户端只接收指定仓库中带有效签名清单的新版本。发布前分别从上个正式版和测试版验证通道、安装取消、启动失败、回退、重新打开混合配置和历史参数。

## 放行前实机检查

用干净的 Windows 系统测试便携版和安装版。验证缺少 WebView2 时的提示、普通用户编辑、管理员映射与配置恢复。接入真实控制器，核对游戏中物理输入隐藏、虚拟设备数量、键鼠输出和触摸板。按住按键时执行 USB 断开、蓝牙重连、休眠恢复、停止、异常退出并重开，检查没有粘键、重复输入或遗留隐藏状态。记录设备、驱动版本和结果。候选包不会自动签名或上传。
