# 安装、升级与版本恢复 · V1 / 0.1

[Orbit](../README.zh-CN.md) · **Legacy / 旧版存档**

当前提供 Windows x64 中文测试安装包及可直接启动的运行目录。代码签名、干净机器与断电验收仍未完成，不称为正式稳定版。

## 玩家入口

- `FreeInput.exe` 是原生 Windows 图形启动器，只启动同目录或登记版本中的 `Mapper.Frontend.exe`，不调用 CMD/PowerShell。默认请求管理员权限；取消 Windows 授权不会启动程序或更改驱动。
- 开始菜单同时提供“普通权限编辑”，对应 `--standard`。普通模式可编辑和监看，实际映射仍按现有规则要求管理员权限。
- 若普通账户在 UAC 中输入另一个管理员账户的凭据，Windows 将使用该管理员账户的个人数据。当前没有跨账户代读配置或迁移机制，不能宣称这类账户切换无感。
- 安装结束不自动启动程序或映射。首次使用自行打开“诊断 → 运行环境”，驱动操作仍独立确认。

## 共享组件与精简包

标准构建不携带 Fixed WebView2，优先使用系统安装的 Evergreen Runtime。Microsoft Edge 浏览器不等同于 WebView2 Runtime，也不把 Beta/Dev/Canary 当作发布前提。主界面创建前用官方 API 检查；缺少时显示不依赖浏览器的引导窗口，可打开微软官方下载页、退出，或在安装完成后重新检测。不会自动下载或执行安装器。

离线电脑可提前下载微软 Evergreen x64 独立安装器，安装一次后供多个软件共用。该运行环境由微软更新，卸载 FreeInput 不会卸载它。依据：[微软 WebView2 分发文档](https://learn.microsoft.com/en-us/microsoft-edge/webview2/concepts/distribution)。

.NET 与输出辅助程序当前继续自包含，避免为了减小包引入新的系统前提；输出辅助进程保留隔离目录。HidHide、虚拟输出驱动和 USB/IP 继续在“诊断 → 运行环境”检测，由玩家确认安装／维护。运行环境页同时显示共享 WebView2 和随包 .NET。可通过构建参数 `-WebViewRuntime <锁定的固定版本目录>` 保留完整独立浏览器包。

启动映射只显示一次跟随深色／浅色／单色主题的确认窗，位于后端校验配置及准备不可变会话快照之后。取消或请求失效均不启动输出；Windows UAC 仍由系统显示，不替换、不绕过。

## 文件与升级

安装器使用稳定的应用 ID，默认安装在 Program Files/FreeInput。布局如下：

```text
FreeInput.exe
versions.ini                    # Current / Previous，只有受限的版本名
versions/<版本及运行包摘要>/      # 完整、相互独立的程序文件
unins000.exe                     # 安装器管理的卸载入口
```

每个新版有单独目录，不覆盖上一个版本。构建前核对运行包完整性，编译时核对每个文件的摘要，安装后逐个核对目标文件。校验失败会锁定失败状态，不更新快捷方式或版本指针，安装返回非零状态并显示失败说明。失败时可能留有未启用的新版本文件，卸载日志会登记这些文件；不声称所有系统变更已经回滚。

成功升级保留上一版，可从开始菜单“启动上一版本”临时使用。默认入口仍指向新版；该入口不会改写配置或自动倒退配置格式。重复安装同一运行包保留上一版记录。暂不自动清理历史版本，以便恢复；后续提供清理界面前不自动删除。

程序运行期间持有全局安装保护标记，安装／卸载会要求先正常退出，不强制结束映射。独立虚拟输出会话的现有全局标记也进入安装阻挡名单。此前未带标记的旧版编辑窗口，需要玩家手动关闭。

## 用户数据及卸载

配置沿用 `%APPDATA%/MapperFrontendV02/Profiles`，布局及偏好仍使用现有用户目录，不搬进 Program Files。卸载只处理安装日志登记的程序、快捷方式及版本指针条目，不使用递归通配删除；用户自己放入的未登记文件保留。

配置、布局、浏览器数据、实测和诊断不删除；HidHide、HIDMaestro、USB/IP、证书不安装也不卸载。未来修改配置格式时，须另外实现迁移备份与旧版兼容判断；目前的“上一版本”只恢复程序选择，不是用户数据回滚。

## 可复现构建

先通过 `tools/build.ps1` 生成并验证完整运行包，再执行：

```powershell
./tools/build-installer.ps1 -Package <runtime> -Destination <新的输出目录> -Compiler <ISCC.exe> -ChineseMessages <ChineseSimplified.isl> -Version 0.1
```

构建输出安装 EXE、SHA256SUMS.txt、INSTALLER.json、编译输入及 Inno Setup 原始许可。交付只需 EXE 和摘要／许可，编译输入留作本机证据。安装引擎保留上游版权，FreeInput 自有启动器和安装脚本仍适用项目 MIT 许可。

固定构建依赖（不进入源码或玩家运行目录）：

- [Inno Setup 6.7.4 官方发布](https://github.com/jrsoftware/issrc/releases/tag/is-6_7_4)：官方安装器 SHA-256 `A549929319F9120716677C685535CA4671E4B937B5FDC87E2585F32D8EB30E8C`；签名发布者 Pyrsys B.V.。可以提取编译器目录使用，不需要在玩家电脑安装它。
- ISCC.exe SHA-256 `F02FA0E5F237B47D7ED1EDAE9B991866EC94FE02AF61EB6A73E94F92FE8E0604`。编译器其他文件须来自同一经签名及摘要验证的官方包，不从不明来源混装。
- [官方源码中的简体中文翻译](https://github.com/jrsoftware/issrc/blob/is-6_7_4/Files/Languages/Unofficial/ChineseSimplified.isl)，SHA-256 `7D544B9BB1D142CFA11F2E5D3CC8ABE2E55F8E066C5124E3772675AA236E1278`，保留原作者说明。

安装顺序、互斥及按日志卸载遵循 [Inno 安装顺序](https://jrsoftware.org/inno-setup/documentation/topic_installorder.htm) 和 [AppMutex 文档](https://jrsoftware.org/inno-setup/documentation/topic_setup_appmutex.htm)。文件回调异常可能由引擎捕获，因此启用新版另有失败标记，不依赖抛出异常来取消启用。

## 验证边界

`tests/installer-lifecycle.ps1` 使用专用应用 ID、普通权限和合成进程验证首次安装、升级、注入校验失败、旧版保留、真实启动器选择当前／上一版本、重复修复、运行期间阻止安装／卸载、卸载保留数据及未登记文件。不会运行真实映射或驱动操作。

最终仍需在专用干净机器检查管理员安装、UAC 拒绝、不同 Windows 版本、重启／断电、磁盘空间不足、杀毒干预及完整实际映射。没有签名的测试包可能遇到 Windows 信誉提示；正式发布前需要确定签名证书。当前没有在线自动更新服务。
