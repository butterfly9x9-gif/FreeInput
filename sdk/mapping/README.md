# FreeInput 独立映射示例

本目录提供独立 C++ 后端的公共 C 接口和命令行。原有逐帧回调接口处理按键子集。Orbit 配置副本可以分别检查、编辑，或用模拟帧离线回放。回放不写入系统键盘、驱动或个人配置目录。新版 Orbit 通过同一套接口编辑和试运行，部署与验收范围见 [P7](../../docs/REFACTOR-P7.zh-CN.md)。

## 操作层

[可导入的商店示例](examples/operation-layers.freeinput.json)中，基础层的 A、B 分别输出空格和 W。按住 LT 达到 20% 后，A 购买物品（E），B 查看详情（F）。松开 LT，下一次按键回到基础层。

在配置名旁用左右箭头切换编辑层，点击层名管理条件及优先顺序。从主页或控件详情新建操作层时，自动选中一个可改名的「新行为 1」（重名时顺延）。它只加入该层，不会自动绑定控件。轮盘旁的左右箭头切换显示范围。显示层名时只列出该层新增或调整的行为，「本配置」按行为 ID 合并各层，「全部」打开行为库。切换编辑层不影响实际运行条件。

[可导入的开镜示例](examples/layers.freeinput.json)中，LT 达到 20% 后仍按住鼠标右键，同时把陀螺仪对应的鼠标视角倍率从 1× 改到 0.5×，X 从 Q 改为 E。退出条件后恢复基础层，新按下的按键才会触发新动作。

使用工作区编辑接口时，在当前配置下写入 `behaviorLayers` 数组。没有此字段时，原有配置照常工作。每层包含以下字段。

| 字段 | 含义 |
| --- | --- |
| `id`、`name` | 当前配置内唯一的稳定标识和显示名 |
| `port` | 输入设备的一个按键、扳机或单轴。直接读取对应输入，保留控件原有映射 |
| `mode` | `hold` 在满足条件期间激活，`toggle` 每次跨入条件时切换一次 |
| `threshold` | 1 到 100 的整数百分比，默认 20。双向轴取绝对值，退出阈值比进入低 3 个百分点，最低为 0.5% |
| `rows` | 按稳定的行为 ID 索引。省略的 `in`、`out` 沿用基础层，两者都设为空数组时本层禁用该行为。可在 `params` 中按 `in\|端口` 或 `out\|端口` 提供完整的单端参数 |

一个配置最多 16 层。可在新建行为的条目上写入 `member: true`，让尚未绑定的行为随该层保存和导出。仅有成员标记的条目不会占用输入。

1. C++ 后端根据原始输入判定哪些层激活。相同行为 ID 优先采用第一个激活层的显式调整。共享操作的关联槽只参与必要的重新编译，不参与抢占。
2. 对于不同的行为 ID，先按输入端口和操作区分。相同手势按层顺序接管，另一种手势及其他输入仍可使用。单轴按当前行程、摇杆局部区域按整形后的命中结果判断交集。同层并行映射规则保持不变。
3. 切换时撤销不再生效的输出。已经按住的数字键需释放再按，连续量按当前采样重新判断。断连清除层开关状态。离线回放的 `activeLayers` 返回当前激活的有效层 ID。

### 快速映射、按键表和记忆

- 编辑命令 `quick`、`bind`、`clear`、`resume`、`instance`、`choose` 接受可选的 `layer` 字段。省略或传空字符串表示基础层。提交 `quick.samples` 时，按住生效的激活键不会计入此次输入。实际运行时激活键仍可有自己的映射。
- 表格预览中每行可以选择操作层，也可以勾选多行一起选择。点击「新建操作层」后，层定义和导入行会一起提交和撤销。「只存入行为库」仅增加输出候选。
- 通过 `table.layers` 提交本次新建的层定义，`rows[].layer` 指定目标，可覆盖 `table.layer` 默认值。相同行为可以出现在多个层中，同层重复提交会被拒绝。方向组合并只在同一层、同一分组内进行。多个输出参数方案通过 `rows[].variant` 的零起始序号选取。
- 各层单独计算输入与输出的占用和唯一性。其他层已经使用 A，仍可在本层选择 A。本层有多个可用方案时，读取 `pending` 中的操作层和候选，提交 `choose` 时原样带回 `layer`、行为 ID、端点、候选序号和版本号。
- 行为库按行为和端口保留可复用的参数。成功启动后，基础层和所有通过运行检查的条件分支都会写入记忆，无需在游戏中逐层触发。草稿、未完成的映射与未获准运行的分支不参与。相同参数去重，不同参数保留为可选方案。同一运行会话中调参会更新本次方案，停止后再次启动可以保留新的方案。

#### 跨配置复用参数

输入和输出各自记录参数曾在哪些层运行过。新配置按基础层或完全相同的层名匹配，不依赖层 ID、顺序、激活按键。自动补齐先检查兼容性、占用和唯一性。只有在安全的候选中才优先使用当前层的历史。多套同层参数仍需选择，找不到同名层时回到原有候选规则。切层、打开已有配置或仅修改层名不会触发整层改写。

在设备上直接点击控件可以使用唯一的本层方案。点击「常用」中的控件可查看所有方案并手动跨层选择。截图导入按每一行的目标层预选输出参数。只有确认启动或运行中应用成功后才更新来源。

第三方前端可读取 `history[行为序号].layerSources["in|陀螺仪"]` 等字段。外层数组按原始方案序号排列，第 0 项对应 `settings`，后续项依次对应 `variants`。内层数组保存曾使用同一参数的层名，空字符串表示基础层，缺少来源或空数组表示来源未知。例如 `[[""], ["开镜","精确瞄准"]]` 代表两套方案。展示时可以按层排序，提交 `variant` 仍须使用原始序号。显式选择优先于历史推荐。旧版没有记录来源的参数不会被推断为基础层参数。

例如以下两行共用一个「确认」行为。第一行写入基础层，第二行与新建的「商店」层一起保存。

```json
{
  "op": "table",
  "layers": [{"id":"shop","name":"商店","port":"LT","mode":"hold","threshold":20,"rows":{}}],
  "rows": [
    {"name":"确认","key":"Enter"},
    {"name":"确认","key":"E","layer":"shop"}
  ]
}
```

## 回放一份 Orbit 配置

按下方步骤构建后，在仓库根目录运行[陀螺仪和摇杆示例](examples/trace.json)。

```powershell
& 'build/mapping-install/bin/freeinput_replay.exe' --trace sdk/mapping/examples/trace.json
```

外部客户端调用 `fi_orbit_trace_v1(request, bytes, error, capacity)`，用 `fi_review_json_v1` 读取报告，再用 `fi_review_close_v1` 释放。每次调用创建独立会话。输入为 UTF-8 JSON，含 `document`、`frames` 和可选的 `preview`。可以直接使用编辑结果的 `document` 字段。

| 帧字段 | 约定 |
| --- | --- |
| `atNs` | 必填，单调不减的到达时间，整数纳秒 |
| `segment` | 连接段。首次设备报告建立连接段，省略时沿用。换段释放旧状态，新段从零时间差起步 |
| `measurementNs`、`imuSegment` | 测量时间默认等于到达时间，零是有效值。同一连接内沿用最近的传感器段。传感器换段只重置运动处理和姿态判定 |
| `keys`、`axes`、`hats` | 普通报告须提供需要保留的完整状态。键值为 0 或 1，顺序按控制器端口筛出的按键。双轴依次为 LS X、LS Y、RS X、RS Y，随后 LT、RT。轴范围为 −32768 至 32767。帽开关用上右下左四位掩码 |
| `gyroDps`、`accel` | 机身 XYZ 三元组，分别用度每秒和米每二次方秒。省略角速度代表没有新运动样本。未提供加速度时模拟水平静置重力 |
| `timer`、`stop` | 单独发送计时唤醒或停止帧。停止帧立即释放并清空状态。需要核对最终释放时应显式发送停止帧 |

报告的 `inspection` 含动作、绑定、转换和拒绝原因。每帧 `events` 给出目标实际收到的离线记录，`nextNs` 是下一次建议唤醒时刻，0 表示无待办。开启 `preview` 会多返回处理实例、输入操作和合并前的输出绑定贡献。物理测量与目标角速度分别采用 `gyroDps` 和 `gyroRadS`，单位不同。

单次请求最多 4 MiB、20,000 帧，相邻到达时间差最多 60 秒。帧数乘以实例数、输入数、输出数及 1 的总和不得超过 120,000。批量补算的连发边沿也有上限。触摸板、按键、摇杆与 IMU 可以在同一次回放中使用。区域引用必须指向当前配置中的有效区域和操作。原生触点穿透使用独立的原始模式。

## 离线编辑配置副本

按下方步骤构建后，在仓库根目录运行[四行为请求](examples/edit.json)。

```powershell
& 'build/mapping-install/bin/freeinput_replay.exe' --edit sdk/mapping/examples/edit.json
```

命令行只操作内存。返回的 `document` 是编辑后的副本，`pending` 列出选项与竞争者，`issues` 列出过滤原因，`inspection` 是 P2 的有效计划和拒绝项。示例中瞄准获得鼠标左键，交互和喝药同时等待 E。防御匹配举盾，恢复 A 长按 715 ms。

外部程序可用 `fi_workspace_edit_v1(request, bytes, directory, error, capacity)`。返回的报告与检查接口共用读取和释放函数，失败返回空句柄。请求使用 UTF-8。文件目录由调用者单独指定，文档内不接受写入路径。

- 内存调用传空指针。第一次给出 `document`、`expected: 0`、唯一事务 `id` 和 `commands`。之后发送上次返回的 `state`、`expected`、新 `id` 和命令。请保留整个状态，单独的配置文档不含撤销记录。
- 文件调用传独立的 UTF-8 目录。首次请求相同，以后省略 `document` 和 `state`。文件名为 `editor-p3.json`，同目录放置备份、锁和恢复版本计数。读取使用 `{"load":true}`。
- 预览时传 `"preview":true`，只返回草稿和诊断。正式提交需要匹配当前修订号。已提交的相同请求在日志保留期内重试不重复执行。撤销用 `{"id":"undo-1","expected":1,"undo":"demo"}`，不要附加命令。仅保留最近 32 笔实际变更。
- 查询具体操作可参考[接口测试](tests/workspace.py)。校验和求解都在副本上执行。有歧义的表格、快速映射或设备转换应先预览后确认。普通历史补齐存在竞争时允许保留待选。
- 编辑时可传与预览相同的 `physical`，包含 `key`、`driver`、`vendor`、`product`、`buttons`、`axes`、`hats`、`contacts`、`gyro` 和 `accel`。后端按可用能力过滤历史候选，再判断唯一性。切换设备时可提交空命令数组刷新候选。请使用返回的新修订号确认选项。离线编辑或手柄标签不匹配时使用该配置保存的设备信息，当前设备不会覆盖配置标签。

单独导出一份配置时，向同一接口发送 `{"exportProfile":"配置 ID","expected":3}`，内存调用同时传 `state`。导出只读，返回 `FreeInput.profile` 第 1 版 JSON，包含同组手柄版本、当前选中的版本、布局、映射参数和相关行为，不含其他配置、全局偏好或历史库。文件含手柄标识，分享前请留意。

导入按行为主名匹配，合并不重复的别名，已有行为保留本地参数优先级。新配置及其手柄版本获得新的标识，同名时追加序号。删除配置保留行为和常用记录，删除最后一份配置会生成空白默认配置。导入与删除均走常规事务，支持预览、版本检查和撤销。

| 命令 op | 输入字段 |
| --- | --- |
| importProfile | file 为上面导出的完整 JSON 对象 |
| renameProfile | profile 为配置 ID，name 为新名称。同组手柄版本一起更名，拒绝空名及其他组已用的名称。单独改名时 executionChanged 为 false |
| deleteProfile | profile 为配置 ID，scope 必填，variant 删除单个手柄版本，library 删除整组 |
| create、rename | name、aliases，改名提供 action ID |
| reorder、delete | order 是所有行为 ID 的顺序，删除指定 action |
| bind | action、side、port，指定 settings 或从 0 开始的 variant。选择已有记录时可带展示时的 revision，拒绝过期下标 |
| clear、resume、forget | action、side，clear 可选 port，forget 指定 port 只清除历史 |
| define、instance | instance 和 definition，编辑时给 settings，指定 slot 仅修改该操作 |
| quick | input 和 output，或给定 samples 数组，每帧提供 ms、down、outputs 和可选 travel |
| table | rows 或 pages，libraryOnly 只入库，directions 控制方向组合并 |
| device、select | controller 和可选 map，空字符串表示明确移除。切换已有版本给 profile ID |

## 桌面编辑与增量试运行

`--edit request.json [工作区目录]` 支持持久化事务。省略目录时在内存中执行。`--export 工作区目录` 只读导出当前工作区报告。单独取报告里的 `document` 即可交给检查、试运行和实际运行接口。报告不含文件工作区的撤销日志。

使用 `"view":"editor"` 可以额外取得 `editor` 视图。既有工作区提交时附带 `edits` 数组，每项提供相对于该视图的字符串路径数组 `path` 和 `value` 或 `"erase":true`。数组下标使用十进制字符串，改变数组长度需替换所属数组。客户端应保存服务端返回的修订号作为下一次的 `expected`。只读查询用 `"load":true`，附加 `"optional":true` 可区分尚未初始化和无法恢复的工作区。

逐帧试运行使用 `fi_preview_open_v1`，传入 `document` 和可选的 `physical` 设备描述。`fi_preview_description_v1` 返回检查、端口标签和手动通道，字符串有效期与句柄相同。`fi_preview_step_v1` 接收一帧回放数据，也可传 `manual` 整数数组，按通道顺序给出万分比。使用 `nextNs` 安排下一次计时唤醒。每帧的结果由 `fi_review_close_v1` 释放。对同一句柄串行调用，最后调用 `fi_preview_close_v1`。[.NET 封装](dotnet/MappingClient.cs) 不依赖桌面项目。

仪表只观察输入时，打开 `{"observe":{"port":"陀螺仪","settings":{"motion":{"mode":"简单"}}}}`，再用 `{"atNs":1000000,"gyroDps":[1,2,3],"accel":[0,0,9.80665],"preview":true}` 推进会话。观察模式不创建输出。返回值中的 `processors` 含节点处理结果，姿态槽位的 `inputs` 含 `travelDeg` 和 `held`。`observe` 与 `document` 互斥。

`atNs` 驱动手势、连发与输出时限。`reportNs` 表示物理报告时间，`measurementNs` 表示 IMU 采样时间。指定过 `imuSegment` 的连接缺少报告时间时使用 `atNs`，旧格式沿用测量时间。多个 IMU 样本共用同一报告时，触摸位移和滑动边沿只消费一次。`segment` 改变或显式 `stop` 会立即释放。`finishingRelease` 只在仍有松开脉冲、没有其他激活输入或保持输出时返回真，省略等同于假。仅可用于无注入试运行的界面反馈。

[混合配置样本](tests/fixtures/mixed-orbit.json) 由隔离桌面自测导出并经原生编辑接口规范化。它保留其他配置、历史、独立四元数映射、共用姿态槽位、松开计时、摇杆、长按及滑动。其采样和预期事件见 [回放测试](tests/execution.py)。

### 编辑和采样约定

- 编辑、自动保存、预览、快速配对、表格识别及导入配置都只改变草稿。手动添加到行为库的输出建议单独保存为 `libraryOutputs`。普通编辑无法修改运行记忆，清除候选使用 `forget`。
- 在运行库确认新会话进入 `active` 或已成功启动的 `paused` 后，宿主对同一已保存修订提交 `{"expected":3,"id":"receipt-1","started":"配置 ID","session":"本次运行的唯一标识"}`，同时传入启动时的 `physical`。加速度计在运行时被判定不可用时传 `gravityBlocked:true`。准备、等待设备、取消和失败均不提交。只记录通过编译且实际可用的输入和对应输出。
- 运行库成功应用调参后，宿主以同一 `session`、新事务 ID 和当前修订号提交 `applied` 代替 `started`。两种确认均单独提交，不混入命令、草稿修改或撤销。采用回复的新修订号，确认本身不要求重新启动映射。相同会话按行为 ID、输入或输出、控件保存最终生效的参数，保留本次运行之前已有的候选。暂停和重连沿用会话，停止后不得再提交该会话的更新，下次成功启动使用新标识。只有同一操作的子项跟随公共参数变化。
- 确认原生待选项时，单独提交一个命令，例如 `{"op":"choose","revision":7,"action":"aim","side":"in","port":"LT","choice":0}`。`revision` 是展示候选时的修订号，`choice` 是该行为该侧 `pending.options` 内从零开始的下标。保留原始顺序与重复显示名。后端取回完整实例与设置，修订号或端口不匹配时重新读取。主动创建绑定仍用 `bind`。
- `executionChanged` 指示这次提交是否需要重新准备执行计划。仅切换背景文字、鼠标操作分配或截图快捷键时保持当前会话。预览或保存失败时继续使用已提交的计划。
- `manual` 按通道顺序叠加在最近的设备报告上，零值移除对应模拟输入。默认由下一份实体报告接管。需要跨报告按住时加 `"holdManual":true`，松开时发送零值。换段与停止清空叠加。模拟操作不会重采触点或重复积分。手动、计时、停止和实体帧须分开发送。
- 鼠标移动的 `analogOutput.paths.xy.mode` 可选 `speed`（速度）、`fixed`（固定量）和 `angle`（视角移动）。视角移动的 `counts` 表示游戏转一圈的鼠标计数，`scale` 是百分比倍率。设置 `viewRoute: "split"` 可分别用 `scaleX`、`scaleY`，两个轴共用一份标定。
- 虚拟摇杆的 `full` 仅用于角速度到摇杆偏移的换算。单轴和线性扳机没有该标定，不接受角速度连续输入。普通二维向量仍可显式投影到单轴。
- `speed` 将归一化推量换算为 count/s。虚拟手柄的 `full`、`limit` 不参与鼠标换算。角速度与 `speed` 组合按现有规则返回 `issues[].code = "incompatible"`，附带 `reason = "angle-required"`，只跳过该行为。客户端可引导玩家选择 `angle` 并设置游戏标定。
- 缺少加速度计时，单独依赖四元数的行为会报告 `missing-sensor`。同一行为还有可用输入时，保留这些输入，并在 `notes` 返回 `input-skipped`。姿态触发仍可用。连续 250 毫秒没有新运动样本时清除旧角速度，重复测量时间戳和普通按键报告不会续期。已识别的保持姿态遵循原有释放规则。
- 视角移动按信号换算角度。角速度按采样时间积分，二维方向按转向规则处理，相对位移按参考跨度换算（`displacement-to-turn`）。1× 下滑过半个参考跨度输出半圈的计数。速度只参与区域判定和速度输出。旧版鼠标 `relative` 的直接计数转成 1× 下的 `counts`，转圈比例保留原有 `counts` 和百分比。虚拟触摸板的 `move: "relative"` 仍单独控制触点移动。
- 触摸相对移动连续 100 毫秒没有新采样时，速度归零。手指接触及持续推住的实体摇杆各自保留原状态。版本 6 的区域引用必须匹配当前板面的类型和操作，失效引用不能借历史参数重新激活。

## 只读检查配置副本

完成下方构建后，从仓库根目录运行以下命令。

```powershell
& 'build/mapping-install/bin/freeinput_replay.exe' --inspect sdk/mapping/examples/ownership.json
```

[四行为示例](examples/ownership.json) 的 `operationInstances` 是离线验证用的显式引用格式。不要把示例写回桌面程序。对旧配置，只读检查当前配置变体的实际绑定，不执行历史补齐。

- `fi_orbit_inspect_v1` 接收 UTF-8 字节和长度。文档级错误会返回空句柄及错误信息。
- `fi_review_json_v1` 返回 UTF-8 报告。调用者应检查 `issues` 和 `notes`。退出码为零只表示读取成功，部分行为仍可能需要处理。
- `fi_review_close_v1` 释放报告。报告字符串仅在句柄有效期间可用。

`processors` 按参数所有者列出公共处理。`actions` 保留各条绑定、局部条件和转换路径。`targets` 是展开后的有效资源。相同目标可以有多条输出绑定，不能根据资源数量推断参数是否共用。

## 自定义滤波 API 1

在打开预览、回放或映射会话前，通过 `fi_filters_v1(request, bytes, directory, error, capacity)` 设置库。请求和路径使用 UTF-8。目录从宿主的可信设置中传入。每个已加载的 SDK 模块使用一个当前库。成功后用 `fi_review_json_v1` 读取 JSON，再调用 `fi_review_close_v1`。失败返回空指针并写入错误缓冲区。

| action | 请求中的其他字段 | 结果 |
|---|---|---|
| load | 指定 directory | 扫描库并返回 filters 和 warnings |
| list | 无 | 当前 filters |
| check | file 为完整源码 | 试运行并返回 filter 清单，不安装 |
| install | file 为完整源码，指定 directory | 验证并写入，再返回库 |
| export | key 为 id@version | file 源码 |
| remove | key，指定 directory | 删除文件并返回库 |
| issues | 无 | 取出并清空当前库 issues |

在 `motion.stages.space` 或 `motion.stages.flat` 使用以下结构。参数为数字，省略的参数使用清单默认值。

```json
{"on":true,"customFilters":[{"key":"freeinput.smooth@1.0.0","enabled":true,"params":{"tau":18,"speed":40,"curve":0}}]}
```

使用 Windows 实时 SDK 的宿主也应在启动和目录变化后调用 `fi_runtime_filters_v1(directory,0)`，用 `fi_runtime_filters_v1(nullptr,1)` 轮询告警。返回的字符串请立即复制，失败用 `fi_runtime_error_v1`。库变更不会替换已构建的处理实例。示例见 [tests/custom_filters.py](tests/custom_filters.py)，编写规范见[滤波指南](../../docs/CUSTOM_FILTERS.zh-CN.md)。

## 独立构建

从仓库根目录执行以下命令。这个构建入口只加载本目录和依赖的原生源码。

```powershell
cmake -S sdk/mapping -B build/mapping-sdk -A x64
cmake --build build/mapping-sdk --config Release
ctest --test-dir build/mapping-sdk -C Release --output-on-failure
cmake --install build/mapping-sdk --config Release --prefix build/mapping-install
```

C++20 用于构建核心。外部 C++ 客户端只需要公开的 [C 头文件](include/freeinput/mapping.h) 和已安装的库。Python 测试在找到解释器时启用。给配置命令添加 `-DFI_TEST_DOTNET=完整的dotnet路径` 可额外运行 .NET 10 客户端。两种语言都不使用前端项目。

## 运行

```powershell
$tool = 'build/mapping-install/bin/freeinput_replay.exe'
& $tool
& $tool --explain
& $tool --save
'1000000 1', '20000000 0' | & $tool --replay
```

直接运行会模拟 A 在 1 ms 按下、20 ms 松开。记录器会收到 HID 键盘用法 44 对应的 Space 按下和松开。每种模式都可在最后加一个 UTF-8 JSON 文件路径。省略文件时用以下配置。

```json
{
  "schema": 1,
  "buttons": ["A"],
  "actions": [
    {
      "id": "jump",
      "name": "跳跃",
      "inputs": [{"button": "A", "gesture": "press"}],
      "keys": [44]
    }
  ]
}
```

- `--save` 将规范化配置写到标准输出。API 返回的 UTF-8 字节可以直接保存，重新载入后不会恢复上次按下的状态。
- `--explain` 列出每个行为解析后的输入索引、手势、时间和目标键码。这里只接受两端都已明确的行为，尚不处理历史候选和自动补齐。
- `--replay` 逐行读入单调时间戳和完整按键状态，例如 `1000000 01` 代表第一个键松开、第二个键按下。时间戳单位是纳秒。用 `151000000 timer` 推进时间，结束输入时在最后时刻停止并释放。长按等情况可显式提供定时器时刻。
- 只支持 `press`、`hold`、`double`、`release`。后三者分别用整数 `ms` 指定长按阈值、双击窗口和松开脉冲时长，范围 1 到 10000。普通按压不接受时长。此示例使用并行判定。
- 行为通过 ID 区分。两个行为可使用同一按键和不同长按阈值。多条行为指向同一个输出时，最后一个持有者松开才发送释放。
- 仅支持 HID 键盘页用法 0x04–0xA4、0xE0–0xE7。每组最多 4096 项，输入绑定与输出绑定总数分别不超过 4096。名称和 ID 最长 256 个 UTF-8 字节。输入和保存文档各自上限为 4 MiB。

## 接口所有权

1. `fi_mapping_open_v1` 校验并编译文档。错误通过返回值和调用者的缓冲区报告。按钮索引按文档顺序生成，可通过 `button_count` 和 `button_id` 枚举。
2. `fi_mapping_document_v1` 与 `fi_mapping_explain_v1` 的字符串由文档持有。需要长期保存时先复制。
3. `fi_replay_start_v1` 为每个会话独立持有计划和运行状态。会话创建成功后允许关闭文档。每个会话的调用必须串行。
4. `fi_replay_step_v1` 处理帧、定时器或停止。回调在调用线程上同步执行，复制事件后返回，禁止保存事件指针、重入或抛出异常。定时器时刻可从 `fi_replay_deadline_v1` 获取。错误的帧和倒退的时间戳不会推进状态。
5. 结束前发送 `FI_STOP_V1` 收齐释放，再调用 `fi_replay_close_v1`。直接关闭只释放内存。已停止的会话不能恢复。内部执行错误需关闭会话重新创建。

## 模块边界

| 模块 | 负责的工作 |
| --- | --- |
| [文档编译](../../src/config/button_document.cpp) | 校验实验配置、分配通道和目标索引、编译执行计划、生成解析结果 |
| [公共接口适配](../../src/app/mapping_api.cpp) | 句柄生命周期、时间和帧校验、同步事件交付 |
| [运行核心](../../src/core/behavior/session.cpp) | 和桌面路径共用的采样、手势计时、行为聚合、输出仲裁和释放 |
| [摇杆计算](../../src/core/mapping/stick_transform.h) | 将实体双轴校准与整形，分别给出区域位置和输出量 |
| [区域判定](../../src/core/geometry/regions.h) | 只读向量、半径及角度规则，返回命中方向和增益 |

独立编译入口和桌面构建共同引用 [同一份原生目标定义](../../src/behavior_targets.cmake)。新客户端不能通过包含内部头文件来获取功能。已有的实体摇杆和触摸板仍各自生成数值，区域判定不读取设备、行为或输出。相对移动的区域按速度判定，位移输出仍使用当前报告的坐标差。

## 编辑器与只读导入

- `fi_workspace_edit_v1` 默认保留完整检查结果。只需文档的客户端可传 `"inspect":false` 省去一次计划检查。可选 `catalog` 是待检查的输出端点数组。只在传入数组时返回 `unsupported`。这两项不改变事务内容。
- 为兼容旧客户端，返回的 `requiresSurface` 固定为 `false`。所有配置都由同一执行器处理，客户端按 `inspection.issues` 显示不可执行的行为。
- `fi_preview_open_v1` 传入 `"inspectOnly":true` 可仅生成计划说明。该句柄拒绝逐帧执行。需要试运行时使用默认模式，并在结束后关闭句柄。
- 迁移预检请求仅含 `import` 一个字段，值为旧版工作区的完整 schema 1 对象。目录参数必须为空。返回 `editor` 和 `migration`。后者含前后数量、差异项、路径与标识的对应表、转换过的鼠标倍率位置以及待确认的区域引用。原有 ID 优先。路径表中的补全标识用于同一份快照的重复核对。位置或顺序改变后不要用它推断两个独立操作属于同一实例。
- 使用 `freeinput_replay --edit request.json` 可以在内存中复现相同请求。导入本身不自动补齐。确认后由客户端使用 `view=editor`、`expected=0` 和唯一事务 ID，向空目录提交返回的 `editor`。正常补齐和待选项从这次提交开始生效。

## 历史、撤销和信号

- 选择历史操作时，后端以实例 ID 验证归属。存在活动兄弟槽位时保留它们的共用参数，仅恢复所选槽位。自动补齐仍严格比较共用参数。显式选择仅改变配置，运行确认才写入行为记忆。
- 文档保持 4 MiB 校验。工作区请求封装上限为 32 MiB，含运行基线和撤销记录的磁盘封装上限为 16 MiB。撤销日志保留至多 32 项，按最近连续记录计 1 MiB 软预算，单项超出时只保留最新项以支持重试和撤销。旧版完整差量可继续读取。
- 按键和离散方向接单向行程时转换为 press-travel，按下走输出响应与最大行程，释放归零。二维连续信号仍需选定分量。方向组合和双轴输出继续接收方向向量。
