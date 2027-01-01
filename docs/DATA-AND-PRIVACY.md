# FreeInput Orbit · 数据与权限 / Data & permissions

[上手指南](START-HERE.zh-CN.md) · [Getting started](START-HERE.md) · [组件来源](THIRD_PARTY.md)

## 哪些内容会保留

以下是 Windows 桌面版的默认位置。安装版与便携版均使用启动账户的本地数据。在资源管理器地址栏输入 `%LOCALAPPDATA%`，然后按表中的相对位置查找。

| 相对位置 / Location | 内容 / Contents |
|---|---|
| `FreeInput\Orbit\Filters\` | 用户选择安装的滤波源码。导出配置时可选择是否附带，分享前请检查源码中的私有信息。 / Local filter scripts, optionally included in profile exports. |
| `FreeInput\Orbit\Native\` | 配置、行为、别名、映射参数、历史、手柄关联、备份和修订信息 / Workspace, bindings, device associations, history and revisions |
| `FreeInput\Orbit\workspace.json` 和 `.bak` | 早期 Orbit 工作区，首次迁移时可能读取 / Earlier Orbit workspace and fallback |
| `FreeInput\Orbit\driver-tools.json` | 驱动工具设置，可能含手选路径 / Driver tool preferences and paths |
| `FreeInput\Orbit\Diagnostics\` | 上次会话摘要 `last-session.txt` 和手动导出的 `FreeInput-*.txt` / Recent session and exported reports |
| `FreeInputDesktopPreview\WebView2\` | 桌面内嵌浏览器的用户数据与缓存 / Embedded browser profile and cache |
| `FreeInput\Updates\` | 更新偏好和临时下载 / Update preferences and temporary downloads |
| `FreeInput\Orbit\Backups\BeforeUpdate-…\` | 应用内更新前的配置与行为记忆快照，仅保存在本机 / Local workspace and memory snapshot before in-app upgrades |
| `FreeInput\Installers\` | 按需下载的 HidHide 安装器 / Optional installer cache |
| `Mapper\hidhide-active.txt` | 隐藏恢复记录，异常退出后可能仍在 / Device visibility recovery journal |

**截图与快速映射。** 录入时程序处理手柄、键鼠输入以及你选取的画面或导入图片。识别进程从标准输入接收 PNG，在本机读取模型，返回文字和位置。预览使用内存中的原图，关闭导入窗口会清空该草稿。确认后保存的是行为、键位及关联信息。原始导入文件仍留在你选择的位置。请只框选按键表，避开聊天、账号等内容。

**软件更新。** 带更新功能的发行包默认在启动后和每 8 小时向 GitHub 请求公开发布列表及对应的签名清单。只有点击下载才会请求程序包。请求不附带配置、行为记忆、截图、设备标识或账号令牌。GitHub 可见正常网络请求的 IP 地址和客户端标识。可在「设置 → 软件更新」关闭自动检查。

**联网与权限。** 本地识别无需上传图片。打开项目链接、主动下载 HidHide 或使用第三方组件的安装与更新功能可能访问外部服务。WebView2 和驱动有各自的运行与更新机制。默认启动器会申请提升权限，普通权限入口适合编辑。留意启动提示中的设备隐藏、驱动和 GameInput 变更，确认后才继续。虚拟输出自检可能短暂创建设备。

**反馈与清理。** 导出诊断生成本地文件。提交前检查设备名称、标识、系统版本、路径、日志、配置名和窗口内容。遮盖个人信息，仅分享复现所需部分。停止映射、确认实体手柄可见并退出后，先备份整个 `FreeInput\Orbit` 文件夹。可单独删除不再需要的诊断和自行导出的文件。需要重置时可把整个工作区移到备份位置，保留回退副本。卸载不会清除个人数据、手动导出的文件或共用驱动。不要靠删除恢复记录解除设备隐藏，请在驱动管理中核查。

## English

Paths above are relative to `%LOCALAPPDATA%` for the Windows account running FreeInput, including portable builds. Using different credentials for elevation can switch workspaces.

- **Capture** · Quick mapping processes controller and keyboard or mouse events. OCR sends the selected image through a local process pipe to the bundled recognizer. The preview keeps the image in memory. Closing the import dialog clears the draft. Confirmed actions, keys and matches can persist. Files you import remain in their original location. Select just the binding table.
- **Software updates** · Supported packages check GitHub for releases and signed metadata shortly after launch and every eight hours. Downloads require a click. GitHub sees normal connection data including IP and user agent. No profile, history, screenshots, hardware identifiers or account tokens are sent. Turn off automatic checks in Settings → Software updates.
- **External services** · Offline recognition requires no image upload. Project links, the optional HidHide download and third-party setup or update tools may contact external services. WebView2 and drivers have their own policies. Review prompts about elevation, device visibility, driver changes and GameInput. The output test may briefly create a virtual device.
- **Reports** · Inspect local exports for device identifiers, user paths, system details, logs and profile names before sharing. Redact personal data and submit only what is needed.
- **Removal** · Stop mapping, check device visibility and exit. Back up the entire `FreeInput\Orbit` folder before moving it aside to reset the workspace. Old reports and manual exports may be removed separately. Uninstall keeps personal data and shared drivers. Resolve pending recovery in driver management before clearing any files.
