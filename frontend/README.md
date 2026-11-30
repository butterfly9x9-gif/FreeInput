# 当前前端

正式入口、构建与交付说明见仓库 README；这里不再保留旧产品启动入口。

React 负责配置/展示，Host 的 ApplicationService 负责真实服务请求和会话关闭；service/profileCompiler.ps1 负责配置翻译。Input/Core/Output 由独立 App 执行。

生产构建固定真实工作区。自动化 UI 用 verification 模式，与生产产物分开。Host 测试存储及服务启动探针使用 Verification 目录，不改个人 Profiles。Windows PowerShell 5.1 的完整脚本入口必须通过 frontend/verify-stage.ps1，不能只测试抽取出来的函数。
