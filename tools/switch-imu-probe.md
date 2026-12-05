# Switch raw IMU cadence probe

开发验证工具，不属于玩家运行时，不修改 FreeInput/FreeHid 的映射逻辑。
Python 3；采集需要 `hidapi` 包（`import hid`），离线分析只依赖标准库。

## 采集

先关闭 FreeInput、Steam 等正在读取手柄的程序。每次只测一只设备。
不要自动改变 HidHide、驱动、固件或持久校准。USB/蓝牙由操作者明确指定。

```powershell
python tools/switch-imu-probe.py --list
python tools/switch-imu-probe.py --transport usb --initialize --seconds 15 --label thirdparty1-still --out X:/project/freeinput-deliverables/switch-imu-evidence
python tools/switch-imu-probe.py --transport bluetooth --initialize --seconds 15 --label joycon1-moving --out X:/project/freeinput-deliverables/switch-imu-evidence
```

非任天堂 VID 使用 `--vid 0xNNNN --pid 0xNNNN`。多设备必须指定 `--index`，索引仅对当前枚举有效。
`--initialize` 执行临时 USB 握手（仅 USB）、请求 0x30 报文和原始 IMU 模式 1，并验证 ACK。
不写 SPI，不改变灵敏度。结束尽力关闭 IMU、切回简单报文；这不是恢复未知的前序应用状态。
已确认设备处于原始模式 1 时，可用 `--raw-mode-confirmed` 替代初始化，只读报文。
禁止把压缩姿态模式作为原始三样本解码；报文 ID 0x30 本身不足以区分两者。

每只手柄分别录制静止、连续缓慢转动、连续较快转动。看到 CAPTURING 后开始对应动作。
记录厂商型号、连接方式、手柄设置及试验动作到 `--label`，不能把型号不同推断成采样规则不同。
Ctrl+C 保存部分记录；正常异常也保存现有证据。强行终止进程会丢失内存中尚未落盘的数据。
最长 60 秒，采集期间内存缓存，结束写盘，避免逐包磁盘写入干扰。

## 数据与解释

JSONL 保留所有接收到的原始字节、读取完成时的 `perf_counter_ns`、初始化/采集/清理阶段及发送命令。
时间戳是主机观察时间，不是总线分析仪时间，也不是传感器采样时刻；主机队列/调度可能使到达成批。
不记录序列号、HID 路径。试验数据存源码外，不提交 Git，也不打进安装包。

```powershell
python tools/switch-imu-probe.py --analyze X:/path/to/capture.jsonl
python tests/test_switch_imu_probe.py
```

分析分别针对完整六轴元组和纯陀螺仪元组，检查：

- 实际完整报文接收率、间隔中位/最大值、Timer 模 256 增量分布（不预设单位）。
- 包内三格完全相同的比例、每格跨包值变化频率。
- 原始线序及反序两种假设的最大“上一包后缀＝下一包前缀”重叠长度。
- 去掉上述重叠后的样本位置数，以及进一步压缩连续相同值后的变化次数/秒。
- 相同窗口重复次数、每秒报告数量和各格变化次数。

这些是**值变化/匹配证据**，不是自动认定的新物理采样。静止、量化、周期运动都可能产生相同值。
本工具不据此为实际映射去重，不强制选定样本顺序，也不把时间设置为 5ms。
只有跨动作、跨时段持续一致的结果才支持某个更新率假设；真实时间语义还要结合计数字段和转角验证。
没有足够原始模式报告时不输出频率结论。清理失败、短报告及采集中断应随结果一起审查。

离线测试涵盖：125Hz 传输承载 200Hz 滑动窗口、反序窗口、375Hz 三格全新、125Hz 三格重复、
1000Hz 传输中的 6/4 重复模式、静止、计数回绕、无效时钟与初始化隔离。离线结果不是实机结论。
