# FreeInput 独立映射示例

本目录提供独立 C++ 后端的公共 C 接口和命令行。原有逐帧回调接口处理按键子集。Orbit 配置副本可以分别检查、编辑，或用模拟帧离线回放。回放不写入系统键盘、驱动或个人配置目录。新版 Orbit 通过同一套接口编辑和试运行，部署与验收范围见 [P7](../../docs/REFACTOR-P7.zh-CN.md)。

## 操作层

[可导入的商店示例](examples/operation-layers.freeinput.json)中，基础层的 A、B 分别输出空格和 W。按住 LT 达到 20% 后，A 购买物品（E），B 查看详情（F）。松开 LT，下一次按键回到基础层。

在配置名旁用左右箭头切换编辑层，点击层名管理条件及显示顺序。「显示基础层」只提供只读对照，不改变当前层的绑定。新建操作层后打开「添加行为」，可新建，也可从其他层或行为库中批量选择。「本配置」只列出当前配置在本层设置的行为。「全部」包含本层在其他配置中用过的行为。点击选中行为，在名称编辑框中管理操作层。切换编辑层不影响实际运行条件。

[可导入的开镜示例](examples/layers.freeinput.json)中，LT 达到 20% 后仍按住鼠标右键，同时把陀螺仪对应的鼠标视角倍率从 1× 改到 0.5×，X 从 Q 改为 E。退出条件后恢复基础层，新按下的按键才会触发新动作。

使用工作区编辑接口时，在当前配置下写入 `behaviorLayers` 数组。没有此字段时，原有配置照常工作。每层包含以下字段。

| 字段 | 含义 |
| --- | --- |
| `id`、`name` | 当前配置内唯一的稳定标识和显示名 |
| `conditions` | 每层合计 1 至 32 条进入、退出条件。旧配置只填顶层 `port`、`mode`（`hold` 或 `toggle`）和可选 `threshold` 时，按单条条件读取 |
| `rows` | 按稳定的行为 ID 索引。每层保存自己的 `in`、`out` 和操作参数。缺少的端点视为空，自动补齐只使用本层记忆。可在 `params` 中按 `in\|端口` 或 `out\|端口` 提供完整的单端参数 |

一个配置最多 16 个条件层。使用 `member: true` 保留尚未绑定的行为。已有文档若只保存了相对基础层的差异，请显式补全本层需要的端点和参数，或通过「共用」添加行为。

### 移动与共用

工作区命令 `assign` 在一个事务中处理多个行为。以下命令把基础层的两个行为共用到商店层和菜单层。

```json
{"op":"assign","mode":"share","from":"","targets":["shop","menu"],"actions":["aim","use"]}
```

- `from` 和 `targets` 使用当前配置的层 ID，空字符串表示基础层。`actions` 使用稳定的行为 ID。名称和别名共用，目标层独立保存两端设置。目标已配置该行为时整批拒绝，不覆盖现有映射。
- `share` 保留来源。逐端优先从目标层历史中按兼容性、占用和唯一性判断。没有该端历史时，`carry` 决定是否带入来源设置，从基础层共用默认开启，从其他层共用默认关闭。从全局目录加入时指定 `"from":"","library":true,"carry":false`。
- `move` 只接受一个目标，转移当前实际设置，保留其他层与已有的历史。`remove` 使用空目标数组，仅移除来源层的本地映射。两种操作都不会删除全局行为。
- `create` 和 `forget` 支持 `layer`。移除常用仅移除本层的端口记录，不解除现有绑定。

1. 后端逐层判定进入和退出条件。全部满足条件的操作层并行生效。仅在没有任何条件层生效时使用基础层。列表顺序只影响显示。有效的空层也能暂停基础层。未配完或编译失败的映射会提示并跳过，空白范围保持空白。
2. 各层独立执行。同一个 A 在同时生效的两层可分别触发空格和 E。若两层都按下同一个输出键，直到最后一个来源释放时才松开。需要跨层使用的行为请显式共用。
3. 切换时撤销不再生效的输出。已经按住的数字键需释放再按，连续量按当前采样重新判断。断连清除层开关状态。离线回放的 `activeLayers` 返回当前激活的有效层 ID。
4. 触摸区域按物理报告追踪落指、移动和抬起。切层不重置落指位置，不重放已消耗的单次滑动。重复交付同一报告中的多个 IMU 样本也不会增加触摸次数。仅用传感器有数据作为切层条件时，执行计划仍会请求传感器样本。

`inspection.notes` 中的操作层提示带有 `layer`（层 ID）和 `layerName`（层名）。`layer-invalid` 和 `layer-unavailable` 保留原有字段，`cause` 提供完整原因。部分输入不可用时，`input-skipped` 保留原始行为 ID、字段和输入名称。请同时按层 ID 和行为 ID 核对 `actions`，避免把其他层的活动行为当作本层可用。

### 进入与退出

例如，长按 A 650 ms 后保持开镜，或者把左摇杆向右推到 65% 以上临时开镜。双击 B 或在触摸板落指均可退出。以下数组放入该层的 `conditions`。

```json
[
  {"port":"A","event":"long","ms":650},
  {"port":"LS","event":"hold","direction":"right","threshold":65,"max":100},
  {"port":"B","event":"double","ms":300,"exit":true},
  {"port":"触摸板","event":"press","exit":true}
]
```

- 任一进入条件满足即可。多个 `hold` 中只要还有一个满足就继续生效，指定 `ms` 可延迟生效。最后一个解除时自动退出，已通过其他条件进入保持状态的除外。`toggle` 每次触发切换一次。
- `press`、`release`、`long`、`double` 分别对应条件成立、解除、持续成立、两次成立。默认进入后保持，设置 `exit: true` 则退出。保持类进入必须配退出或切换。长按时长为 1–60000 ms，默认 400。双击从首次释放到第二次按下算，间隔上限为 1–3000 ms，默认 250。计时使用会话时钟，主机应在 `nextNs` 唤醒。
- 同一时刻多条退出只执行一次，退出优先于进入。显式退出清掉本层待触发的计时和保持状态。已按住的控件要先解除再触发。
- `threshold` 与 `max` 为 1–100 的整数百分比，下限不超过上限，缺省为 20 和 100。已激活后在边界保留 3 个百分点的回差，回中解除。取整形前的物理行程。单轴默认取绝对值，也可设 `direction` 为 `positive` 或 `negative`。双轴默认任意方向，可选顺时针八个 45° 扇区 `up`、`upRight`、`right`、`downRight`、`down`、`downLeft`、`left`、`upLeft`。
- `触摸板` 默认判断是否至少有一根手指接触，`click: true` 改为实体按压。`陀螺仪` 默认判断传感器是否持续上报，250 ms 无新样本即失效。指定 `action` 为基础层行为 ID 时，还须满足该行为的陀螺仪启停设置。静止也可启用。只引用基础层，避免切层后改写自身条件。
- 条件引用的设备控件或陀螺仪行为缺失时，检查结果的 `notes` 返回 `layer-unavailable`，跳过整层，保留其他层。这样不会留下缺少退出条件的映射。

### 系统光标

菜单层可直接使用 `"conditions":[{"system":"cursor","state":"visible","event":"hold"}]`。若开镜层同时满足 LT 按住条件，两层会一起运行。关闭菜单后，仍按住 LT 就继续使用开镜层。松开 LT 且没有其他层生效时回到基础层。

| 设置 | state | event | 退出条件 |
| --- | --- | --- | --- |
| 显示期间生效 | visible | hold | 隐藏后解除这条条件 |
| 隐藏期间生效 | hidden | hold | 显示后解除这条条件 |
| 出现后保持 | visible | press | 需配退出或切换 |
| 消失后保持 | hidden | press | 需配退出或切换 |

把后两项加上 `"exit":true` 可分别在光标出现、消失时退出。系统条件不填设备端口，不占用快速映射的输入。只有 `system`、`state`、`event` 和可选的 `exit` 有效。

回放和逐帧预览可以在设备帧或计时帧携带 `cursor`。例如 `{"atNs":50000000,"timer":true,"cursor":"visible"}` 在无新手柄报告时更新光标。省略字段则沿用当前值。取值为 `hidden`、`visible`、`unavailable`。传入防抖后的系统光标状态。切换窗口或回到桌面时，直接传入当前显隐值，显隐变化会触发对应的进入或退出事件。

初始、停止和换段时状态不可用。仅在无法取得可靠的光标状态时传入 `unavailable`，这会解除光标触发的临时及保持状态，独立的手柄条件仍然有效。第一份有效读数用于判断持续条件，不生成出现或消失事件。

### 整套映射

每份手柄配置和每个操作层可分别写入 `padDefaults`。例如在基础层启用 DSE，保留右摇杆的默认输出并单独停用陀螺仪穿透，可以在该配置中加入以下字段。

```json
{"padDefaults": {"DSE": {"enabled": true, "disabled": ["陀螺仪"]}}}
```

目标可选 `Xbox`、`DS4`、`DSE`、`Switch 1`、`Switch 2`，允许同时开启。省略某个型号即不为它生成默认映射。将已有条目的 `enabled` 设为 `false` 可以保留单项停用列表。操作层独立指定同名字段。基础层的设置只在没有其他层生效时参与执行。

后端按实体位置和可用能力生成默认映射。例如南侧面键在 Xbox 上是 A，在 DS4 上是 ×。只有通过执行检查的显式绑定才占用输入。未配完、被拒绝的行为会保留诊断，其他映射可以继续运行。

- 单独改动虚拟手柄的一个输出，仅覆盖相应型号上使用该实体输入的默认映射。键鼠映射则占用各型号对应的同一输入。组合键成员、启停键和摇杆按压各自独立。
- 同一虚拟设备上的显式陀螺仪输出和触点位置优先于整套映射的穿透。多个操作层同时生效时也遵守这条规则，显式输出为零时仍然有效。触摸板按键可以单独绑定。
- 移除显式绑定后，整套映射会恢复此前未停用的对应项。检查报告中的 `implicit` 项不加入行为库，不写入记忆，也不参与自动补齐。

`view=editor` 返回的 `padRoutes` 按操作层 ID 分组，空字符串代表基础层。每项的 `input`、`output`、`source` 和 `target` 给出两端及其参数。`disabled` 表示玩家已停用，`occupied` 表示当前被显式绑定覆盖，`targetOccupied` 标明目标已被占用。只有两端可用且未停用的默认映射才能转为独立行为。

右键打开详情使用本地草稿。有实质修改时向工作区提交一次命令，例如把 DSE 的 L2 最大输出设为 90%。

```json
{"op":"promotePad","side":"out","input":"LT","output":"DSE / L2","settings":{"analogOutput":{"type":"trigger","route":"x","paths":{"x":{"mode":"continuous","limit":90}}}}}
```

如果编辑器展开了默认值，可附加打开时该侧的 `initial` 参数。后端会重新核对当前操作层和可用映射，忽略纯显示变化。`side=out` 只修改选中的目标，`side=in` 一起修改同一输入且 `group` 相同的默认项。分组由后端生成，不需要客户端解析。修改成功后返回 `affected`，行为记忆仍按实际启动或运行中应用的结果更新。

### 适配另一只手柄

使用 `preview=true`，在 `device` 命令中传入目标 `controller` 和 `review=true`，检查基础层和其他层。读取 `pending` 中 `kind=device` 的 `references`、`missing` 和 `withoutGravity`。每条引用列出涉及的行为 ID、操作层及切换条件。确认后省略 `review`，提交同一目标手柄和 `map`。例如 `{"FnL":"X"}` 会同时替换直接绑定、组合成员、陀螺仪启停键和进出层条件，原手柄配置保留。移除缺失的条件键时，相关层会保持不可用，直到重新指定条件。

适配时按操作层 ID 检查控件占用。不同层可以替换为同一输入，同层冲突会在 `missing` 中标为 `duplicate replacement`。预览的 `drafts` 列出原配置中无法通过绑定校验的条目，包含 `layer`、`scope`、`action` 和 `code`。原有错误可随配置保留，执行时仍由编译器检查。替换引入的新错误会阻止提交。选择替换后，可带上 `map` 再次预览。

### 快速映射、按键表和记忆

快速映射按当前操作层的实际绑定和记忆组合逐项校验，只有可以配对的方案才参加排序。预览和提交使用相同的绑定检查。移除行为或仅共用行为名称时，不要求原绑定可执行。

`inspection.layers` 按操作层提供 `id`、`name`、`available` 和 `actions`。后者包括整套映射生成的可执行项。`available=true` 且 `actions=0` 表示该层仍可进入，进入后基础层暂停。其他同时激活的层继续运行。`available=false` 表示该层无法进入。通过 `notes[].layer` 和 `notes[].action` 匹配具体原因，不能用同名的基础层行为代替。

- `quick` 可直接提交一对输入输出，例如 `{"op":"quick","input":"B","output":"DS4 / ×","layer":"shop"}`。已有整套映射提供相同连接时，`affected` 为空，无需新建行为。存在多个候选时先展示 `pending`。已绑定和本层记忆中的参数优先，只有确实缺少的一端才使用默认值。
- 点选虚拟手柄时也可以提交 `{"op":"quick","output":"DSE / LS","padSample":{"down":[],"held":[],"travel":{"LT":0.1},"sticks":{"RS":0.8}}}`。`held` 是上一帧仍在激活的控件，扳机行程和摇杆推幅取 0 到 1。编辑器可从 `quickRules` 读取百分比阈值和采集时长，后端会重新判断样本并排除按住生效的层条件键。
- 编辑命令 `quick`、`promotePad`、`bind`、`clear`、`resume`、`instance`、`choose` 接受可选的 `layer` 字段。省略或传空字符串表示基础层。提交 `quick.samples` 时，按住生效的激活键不会计入此次输入。实际运行时激活键仍可有自己的映射。
- 表格预览中每行可以选择操作层，也可以勾选多行一起选择。点击「新建操作层」后，层定义和导入行会一起提交和撤销。「只存入当前层行为库」仅增加输出候选。
- 通过 `table.layers` 提交本次新建的层定义，`rows[].layer` 指定目标，可覆盖 `table.layer` 默认值。相同行为可以出现在多个层中，同层重复提交会被拒绝。方向组合并只在同一层、同一分组内进行。多个输出参数方案通过 `rows[].variant` 的零起始序号选取。
- 各层单独计算输入与输出的占用和唯一性。其他层已经使用 A，仍可在本层选择 A。本层有多个可用方案时，读取 `pending` 中的操作层和候选，提交 `choose` 时原样带回 `layer`、行为 ID、端点、候选序号和版本号。
- 行为库按行为和端口保留可复用的参数。成功启动后，基础层和所有通过运行检查的条件分支都会写入记忆，无需在游戏中逐层触发。草稿、未完成的映射与未获准运行的分支不参与。相同参数去重，不同参数保留为可选方案。同一运行会话中调参会更新本次方案，停止后再次启动可以保留新的方案。

#### 跨配置复用参数

输入和输出按操作层分别记录。`libraryKey` 是跨配置的记忆标识，未指定时采用层名，基础层使用空字符串。编辑器改名时保留原标识。自动补齐只评估本层的历史，排除不兼容、已占用和存在竞争的候选。仍有多个可行方案时由玩家选择。

直接点击浅粉色控件可使用唯一的本层方案。「常用」可选本层的其他方案。按键表中选择「共用到多层」会展开为每层一行，可逐层修改输出。只有成功启动或运行中应用成功后才更新运行记忆。

调用工作区接口时，三种绑定意图分别处理。

| 玩家操作 | 客户端请求 | 参数来源 |
| --- | --- | --- |
| 在详情中手动绑定 | `bind` 携带 `settings`，默认值可传 `{}` | 当前操作及选定槽位的参数。触摸板区域的有效参数来自当前层的 `touchBoard`，修改区域要同时提交区域编辑 |
| 从常用或浅粉色控件恢复 | `bind` 携带 `variant` 和展示时的 `revision` | 选中的完整方案，包括当前操作的共用设置和选定槽位。已有其他槽位时保护其共用设置 |
| 自动补齐另一端 | 绑定一端后查看返回的 `pending` | 后端先评估各方案的实际参数，再分配可用的候选。需要选择时使用 `choose`，同时传入 `revision` 和原始 `choice` 序号 |

直接恢复触摸区域前可用 `preview: true` 预检。若该行为返回 `kind: "review"` 且选项含 `keepCommon: true`，请提示玩家已有行为在使用共用设置。确认后按原版本号重发同一个 `bind`，附加 `keepCommon: true`。取消时无需写入。查看 `affected` 可获得共享此区域的行为 ID。自动补齐中的同类提示通过 `choose` 确认。

配置文件中已有绑定即使省略参数也会采用其默认值。单独打开配置不会把后来学到的另一套历史写进去。调整陀螺仪编辑器的视角、分页、焦点可保存界面状态，`executionChanged` 保持为 `false`。脚本参数中的同名字段仍由脚本使用。

第三方前端可读取 `history[行为序号].layerSources["in|陀螺仪"]` 等字段。外层数组按原始方案序号排列，第 0 项对应 `settings`，后续项依次对应 `variants`。内层数组保存曾使用同一参数的层名，空字符串表示基础层，缺少来源或空数组表示来源未知。例如 `[[""], ["开镜","精确瞄准"]]` 代表两套方案。展示时只列出本层方案，提交 `variant` 时仍须使用原始序号。没有来源的旧记录仅在基础层可见。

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
| `gyroBiasDps` | 本次测量可选的三轴零偏，单位 °/s。适用于回放和仪表观察。缺省为零，仅参与非穿透处理，行为参数中的旧零偏不再生效 |
| `timer`、`stop` | 单独发送计时唤醒或停止帧。停止帧立即释放并清空状态。需要核对最终释放时应显式发送停止帧 |

报告的 `inspection` 含动作、绑定、转换和拒绝原因。每帧 `events` 给出目标实际收到的离线记录，`nextNs` 是下一次建议唤醒时刻，0 表示无待办。开启 `preview` 会多返回处理实例、输入操作和合并前的输出绑定贡献。物理测量与目标角速度分别采用 `gyroDps` 和 `gyroRadS`，单位不同。

单次请求最多 4 MiB、20,000 帧，相邻到达时间差最多 60 秒。帧数乘以实例数、输入数、输出数及 1 的总和不得超过 120,000。批量补算的连发边沿也有上限。触摸板、按键、摇杆与 IMU 可以在同一次回放中使用。区域引用必须指向当前配置中的有效区域和操作。原生触点穿透使用独立的原始模式。

### 方向输入与视角移动

输入的 `stickRanges` 使用整形后的有效行程百分比，包含两端，回中不触发。`whole`、`ring` 和旧的 `inner`、`outer` 都按 `lo`、`hi` 选取同一种径向范围。只有 0–100% 表示整体。范围内保留原有的方向和强度。缩减只改变强度。若内死区为 20%，有效行程的 50% 对应原始行程的 60%。

可选的 `holdBand` 用两个百分比指定维持范围，必须覆盖激活范围。省略时，进入和退出共用同一范围。单轴与扳机把它放在 `axisBand` 旁边，双轴把它放在各个 `stickRanges` 项内，区域摇杆把它放在 `slots[].range` 内。每个区域独立判定，维持范围只改变行程边界。越过方向边界、回中、换指、失去操作层占用或断开连接后，必须重新进入激活范围。

下例中，首次推到有效行程 85% 没有输出。推到 90% 后开始输出，退到 85% 仍可沿圈跟转。低于 82.5% 后解除，再推到 90% 才重新拨动。输入范围同样适用于其他输出。转向时间与时间指数由鼠标输出定义。

```json
{"stickRanges":[{"kind":"ring","lo":90,"hi":100,"holdBand":[82.5,100]}]}
```

```json
{"analogOutput":{"route":"xy","paths":{"xy":{"mode":"angle","counts":3600,"angleFlags":{"turnMs":100,"timeExponent":0,"followTurn":true}}}}}
```

`DirectionToTurn` 收到方向时以上方为 0°，顺时针为正。首次转向按二次缓出推进。`turnMs` 是转过 180° 的时间，接受 0–300 的整数毫秒，默认 100，0 立即完成。`timeExponent` 接受 0–2，默认 0。非零转角用时为 `turnMs × (|转角| / 180°) ^ timeExponent`，按纳秒取整。转角取自刚进入范围的方向，不受鼠标标定和倍率影响。将示例中的指数改为 1，90° 耗时 50 ms，45° 耗时 25 ms，180° 仍为 100 ms。

默认开启的 `followTurn` 允许在范围内继续跟转。时间指数只作用于首次转向。陀螺仪角速度和触点位移分别在自己的采样时刻换算，均不经过转向计时。

跟转按相邻方向的最短有符号角度计算。只要仍在维持范围内，内收和外推按同一规则处理。大角度转动在当前采样直接输出，小角度沿用 64 ms 滑动平均，两者之间按角度混合。无需等待后续报告确认回位，微小往返也不会因单边衰减而累积偏移。

退出范围后停止跟转并清空剩余平滑量，已开始的首次拨动仍会完成。退出前已经输出的角度不回退。重新达到激活范围会触发新拨动。转向动画与跟转平滑使用输出时钟，空闲时仍需按 `nextNs` 唤醒。

示例中按默认指数向右进入范围，50 ms 时累计输出 675 个计数，100 ms 时累计 900。松杆后应继续按 `nextNs` 发送计时帧。转向期间退出范围又重新激活时，新拨动从上一次已输出的位置开始，立即取消旧拨动尚未输出的部分。即使新拨动与旧拨动方向相同，或新方向为正前方，也遵循这条规则。仍在维持范围内时改变方向只会跟转。同一时刻的陀螺仪输入照常叠加。停止、连接换段或操作层收回该输入时取消余量。

## 离线编辑配置副本

按下方步骤构建后，在仓库根目录运行[四行为请求](examples/edit.json)。

```powershell
& 'build/mapping-install/bin/freeinput_replay.exe' --edit sdk/mapping/examples/edit.json
```

命令行只操作内存。返回的 `document` 是编辑后的副本，`pending` 列出选项与竞争者，`issues` 列出过滤原因，`inspection` 是 P2 的有效计划和拒绝项。示例中瞄准获得鼠标左键，交互和喝药同时等待 E。防御匹配举盾，恢复 A 长按 715 ms。

外部程序可用 `fi_workspace_edit_v1(request, bytes, directory, error, capacity)`。返回的报告与检查接口共用读取和释放函数，失败返回空句柄。请求使用 UTF-8。文件目录由调用者单独指定，文档内不接受写入路径。

- 内存调用传空指针。第一次给出 `document`、`expected: 0`、唯一事务 `id` 和 `commands`。之后发送上次返回的 `state`、`expected`、新 `id` 和命令。请保留整个状态，单独的配置文档不含撤销记录。
- 文件调用传独立的 UTF-8 目录。首次请求相同，以后省略 `document` 和 `state`。文件名为 `editor-p3.json`，同目录放置备份、锁和恢复版本计数。读取使用 `{"load":true}`。
- 使用 `{"load":true,"view":"editor","optional":true}` 时，即使首次打开没有文档，响应也提供 `editorView`。按记录名读取仅用于界面的直接子字段，例如 `analogOutput.editAxis`。旧字段 `motionView` 与 `editorView.motion` 相同。共享操作模板的 `operationTemplate.common` 遵循相同规则。自定义脚本的 `params` 中同名参数仍需完整保存、比较和恢复。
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
| quick | input 和 output，或 padSample 和 output，或给定 samples 数组，每帧提供 ms、down、outputs 和可选 travel |
| promotePad | input、output、side、settings 和可选的 initial、layer |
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

- 编辑、自动保存、预览、快速配对、表格识别及导入配置都只改变草稿。手动添加到行为库的输出建议在基础层保存为 `libraryOutputs`，其他层保存在 `layerSuggestions`。普通编辑无法修改运行记忆，清除候选使用 `forget`。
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

## 自定义整形（Filter API 1、2 和 3）

API 3 增加 `curve` 参数。配置的 `params` 中保存归一化内部节点、平滑与反转选项。Lua 调用 `params.response(t)` 在后端求值，response 为参数名。可选的 `visualization` 在脚本清单中声明。观测结果的 `processors[操作标识].monitors[维度字符串][脚本版本键]` 仅在有读数时出现，内容为 `{x,y,z,active}`。无需渲染图表也能执行。详见[曲线和监看示例](../../docs/CUSTOM_FILTERS.zh-CN.md)。

脚本清单的版本与宿主 C 接口版本独立。API 1 沿用原执行位置。API 2 脚本用 `stages` 声明接入阶段，读取 `input.stage`，可返回 `skip=true` 或 `skip={x=true}` 跳过当前样本的内置处理。配置仍只引用脚本版本及参数，宿主无需按阶段调用脚本。完整示例见 [opposite-aim.fifilter](examples/opposite-aim.fifilter)。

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

在陀螺仪的 `motion.stages.space`、`motion.stages.flat` 或摇杆及双轴组合的 `stickShape` 使用以下结构。脚本须声明对应的 targets 和 dimensions，旧脚本默认仅支持陀螺仪。下例为陀螺仪。参数为数字或 API 3 曲线对象，省略的参数使用清单默认值。

```json
{"on":true,"customFilters":[{"key":"freeinput.smooth@1.0.0","enabled":true,"params":{"tau":18,"speed":40,"curve":0}}]}
```

使用 Windows 实时 SDK 的宿主也应在启动和目录变化后调用 `fi_runtime_filters_v1(directory,0)`，用 `fi_runtime_filters_v1(nullptr,1)` 轮询告警。返回的字符串请立即复制，失败用 `fi_runtime_error_v1`。库变更不会替换已构建的处理实例。示例见 [tests/custom_filters.py](tests/custom_filters.py)，编写规范见[整形脚本指南](../../docs/CUSTOM_FILTERS.zh-CN.md)。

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
