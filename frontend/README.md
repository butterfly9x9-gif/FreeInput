# 桌面客户端

新版 [Orbit](Orbit/Orbit.csproj) 的构建、可选模块、回退与验收见 [P7](../docs/REFACTOR-P7.zh-CN.md)。前后端接口见 [映射 SDK](../sdk/mapping/README.md) 和 [运行库 SDK](../sdk/runtime/README.md)。

## 旧版 V1

React 负责配置/展示，Host 的 ApplicationService 负责真实服务请求和会话关闭；service/profileCompiler.ps1 负责配置翻译。Input/Core/Output 由独立 App 执行。

生产构建固定真实工作区。自动化 UI 用 verification 模式，与生产产物分开。Host 测试存储及服务启动探针使用 Verification 目录，不改个人 Profiles。Windows PowerShell 5.1 的完整脚本入口必须通过 frontend/verify-stage.ps1，不能只测试抽取出来的函数。
