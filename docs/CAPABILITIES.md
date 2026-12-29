# v0.2.0 能力与验证边界

|能力|实现/接入|验证方式与限制|
|---|---|---|
|按键/层/普通/长按/双击/释放/组合|Core + UI + 正式编译|纯状态机、时间边界、Output交付和App回放；游戏采样另验|
|摇杆/扳机/四八方向/曲线|Core + 双向编辑器|归一化、迟滞、分段曲线和编译；真实死区依手柄/游戏|
|Flick Stick / 单 Flick|独立Core引擎 + 输出控件|角度、重新布防、共享360标定与编译；游戏标定由用户提供|
|Simple / Quaternion / 三种空间策略|各自状态与数学 + UI|确定轨迹、坐标/增益/目标与生命周期回放；六轴绝对航向可漂移|
|WDP / Peak Stop / 组合，三强度路径|版本化生产算法 + UI|新强度表909组；扩展区属实验，不声称已找到最佳手感|
|虚拟IMU / 原生IMU穿透|Core语义 + 平台报告适配|一致性、量化、样本时间/停用；目标必须声明IMU能力|
|陀螺仪启停|按钮/轴阈值 + 三模式|与普通映射隔离，状态/编译验证|
|姿态六向映射|Core 独立姿态状态 + UI + 正式编译|角度迟滞、保持/单次、启停、异常输入与生命周期；六轴偏航为相对朝向|
|未校准先使用 / 手动静止校准|来源级零偏状态 + Host 控制|原始有效样本先使用、批次切换、失败保留旧零偏；实际漂移与设备有关|
|触摸区域、重叠、外部模式、鼠标、摇杆、Flick、滑动|Core + UI + 编译器|几何/重接触/组合目标与报告契约；硬件面积、采样影响体验|
|触摸穿透|实体字段到虚拟原生触点|支持声明触摸能力的目标（DSE、DS4）；不是任意游戏必然支持|
|虚拟DSE/DS4/Xbox/Switch|Windows平台适配 + HIDMaestro|描述符/报告/目标预检；驱动部署、游戏原生识别另验|
|键鼠输出|Windows SendInput适配|有序动作、释放、范围/白名单；安全桌面/游戏限制另验|
|反馈/震动|虚拟反馈→专属路由→实体执行器|路由隔离、停止/回调生命周期；具体实体反馈能力有限|
|身份/枚举/连接/多来源|Input + Windows适配|协议回放、实例隔离、逻辑聚合、自虚拟排除；未知HID能力不猜测|
|自动保存/编译/应用/输入监看/停止|Host + 服务 + App|自动保存默认开启，串行版本/切换/删除/恢复检查；运行会话仍显式应用|
|诊断摘要与一键导出|Host 状态与本地 TXT 导出|真实状态解析、目录回退、有限日志；不改变运行或驱动状态|
|游戏角度校准插件|暂停，实验·未完成|主体 UI 入口禁用，初版包不附带；现有失败记录保留|
|便携运行|自包含.NET + 共享WebView2，固定版本可选|缺少共享组件时提供微软安装引导；第三方电脑策略仍可能限制写入/执行|

输入协议现有 PS4/DSE USB/BT、Switch/Joy-Con/Switch2、Xbox USB/无线/BT、SDL来源协议片段和通用HID/原生快照入口；拥有解析代码不代表所有固件、传输和输出组合都经过本轮实机测试。SDL来源知识不是一个可由UI直接启动的第二映射运行时。

本轮不安装驱动、不改变实体可见性，不把受控报告回放标为真实虚拟设备或游戏验收。发布验收与剩余事项见 RELEASE_READINESS.md。

### Controller-family translation update
See [controller families](CONTROLLER_FAMILIES.md) for GameSir G7 Pro/Tarantula 8K, Flydigi V1/V2 and Apex 2. Legacy receivers may use numbered protocol channels without model identity. Apex 2 air-motion bytes are preserved but not advertised as calibrated six-axis IMU. Hardware validation is explicitly separate from fixture and standard-HID roundtrip validation.
