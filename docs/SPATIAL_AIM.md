# FreeInput 空间瞄准算法与复用

本文说明当前实际参与映射的三个空间投影：**Gravity-Ray、AxisSpace、AxisRay**。
它们把一次真实陀螺仪测量转换成水平、垂直两个角度增量；不是滤波器、静止校准器，也不是游戏响应曲线的反求器。

## 对应代码

| 界面名称 | 配置值 | 实现 |
| --- | --- | --- |
| Gravity-Ray | `gravity_ray` | `src/core/gyro/quaternion_motion/gravity_ray_aim.h` → `gravity_ray_aim()` |
| AxisSpace | `space_local_pitch` | `src/core/gyro/quaternion_motion/axis_space_aim.h` → `axis_space_aim()` |
| AxisRay | `space_usb_latitude` | `src/core/gyro/quaternion_motion/axis_ray_aim.h` → `axis_ray_aim()` |

`frontend/service/profileCompiler.ps1` 将界面选择写入以上配置值；`src/config/profile_document.cpp` 读取它们；`src/core/gyro/quaternion_motion/pipeline.cpp` 调用上表的后端实现。
三种算法各有独立头文件和函数入口。AxisSpace、AxisRay 的共同水平投影位于 `axis_projection.h`；射线计算复用 Gravity-Ray。`space_aim.h` 仅保留配置枚举与兼容分派，主程序通过它调用相同实现，旧配置值不变。

独立分发包包含上述三个算法头文件、`axis_projection.h`、兼容入口 `space_aim.h`，以及 `src/core/gyro/quaternion_motion/math.h`、`src/contracts/motion_types.h`，共七个头文件。调用方可以直接包含所需算法的头文件。C++20，无 SDL、Windows、HIDMaestro 或前端依赖。

## 输入约定

- `q` 是本次测量开始前的单位四元数，将本机坐标旋转到参考坐标，存储顺序 `(w,x,y,z)`。
- 参考坐标的向上方向为 `U=(0,1,0)`；瞄准射线在本机坐标中的方向为 `f=(0,0,-1)`。
- `d=(dx,dy,dz)` 是本次测量的本机旋转向量，单位弧度。无额外三维处理时，`d = ω × Δt`，其中 `ω` 是校正偏置后的 rad/s，`Δt` 来自实际测量时间。
- 输出 `h,v` 也是弧度增量，不是角速度、鼠标像素或鼠标 counts。水平正方向约定为屏幕向右，垂直正方向为向上；接入鼠标时需处理系统 Y 轴方向。

四元数的预测姿态为 `q' = q · Exp(d)`，旋转向量的指数映射使用半角构造四元数。
调用方不能把“角速度”直接传给需要“角度增量”的接口，也不能用 UI 刷新间隔代替输入样本时间。

## Gravity-Ray：重力方向的横转，加射线仰角变化

先把本机旋转增量转换到参考坐标：

`d_world = R(q) d`

水平角增量：

`h = -d_world.y`

它取绕参考竖直轴的转动分量，手柄怎样倾斜都会参与坐标转换。这里包含本机三个轴对参考竖直轴的贡献。

再观察瞄准射线在本次测量前后的仰角：

`r0 = R(q) f`

`r1 = R(q · Exp(d)) f`

`v = asin(clamp(r1.y,-1,1)) - asin(clamp(r0.y,-1,1))`

因此纵向跟随射线相对水平面的仰角变化。姿态融合随后根据重力修正的角度不会被当作玩家新转动额外输出。

## AxisSpace：随倾斜混合横转，本机俯仰控制纵向

把参考向上方向变换回本机坐标：

`u = R(q)⁻¹ U = (ux,uy,uz)`

水平角增量：

`h = -(dy·uy + dz·uz)`

垂直角增量：

`v = dx`

水平只使用本机 Y、Z 两轴，根据手柄当前相对重力的倾斜自动改变权重；本机 X 轴留给纵向。此处**没有**除以 `sqrt(uy²+uz²)`：接近 `|ux|=1` 时，水平贡献会自然衰减，不能自行加入归一化并仍称为相同实现。

与 Gravity-Ray 的水平差别可以直接写成：Gravity-Ray 还包含 `-dx·ux`，AxisSpace 不包含它。

## AxisRay：AxisSpace 的横转，加射线纵向

水平与 AxisSpace 完全相同：

`h = -(dy·uy + dz·uz)`

纵向与 Gravity-Ray 完全相同：

`v = latitude(R(q · Exp(d)) f) - latitude(R(q) f)`

所以 AxisSpace 与 AxisRay 在某些平放动作中相同，在倾斜、滚转、接近朝天或朝地时可能不同。

| 算法 | 水平使用 | 垂直使用 |
| --- | --- | --- |
| Gravity-Ray | 全部三轴在参考竖直轴上的投影 | 射线仰角差 |
| AxisSpace | 本机 Y/Z 在参考竖直轴上的投影 | 本机 X 转角 |
| AxisRay | 本机 Y/Z 在参考竖直轴上的投影 | 射线仰角差 |

## 接入顺序与边界

1. 将设备原始轴、单位、符号转换到约定的本机坐标，提供真实测量间隔。
2. 获取当前样本之前的参考姿态 `q`。首次建立姿态时，不凭空产生一个转动增量。
3. 对本次测量形成 `d`，调用所选投影函数得到 `h,v`。
4. 以同一个 `Δt` 将角增量转换成二维角速度，先经过二维 AimFilter，再应用死区、缩减、加速与用户灵敏度，最后换回该样本的角增量并进入目标输出适配。滤波与整形的顺序不能任意交换。
5. 更新传感器融合姿态用于下一次测量；重力修正本身不单独产生鼠标运动。

FreeInput 的实际管线还保留三维处理及旧配置兼容分支；上面描述的是空间投影的契约，不承诺复制投影头文件就自动获得完整 FreeInput 手感。需要完整手感时还必须复用相同的校准、二维处理、时间与输出约定。

对于鼠标，正确设置 counts/360 后，可将角增量按 `counts = angle × counts360 / (2π)` 转换，并累计小数余量。对于虚拟 IMU，需要与游戏实际采用的空间算法匹配；对于虚拟摇杆，还需要游戏响应的反求，当前暂停的校准插件不提供已验证模型。

六轴融合没有绝对航向参考，也不能可靠区分所有持续线性加速度与重力。射线仰角位于 `[-π/2,π/2]`，经过顶点后会折返，不能把它误解为无限累积的俯仰欧拉角。大时间缺口应由调用方明确重置或拒绝，不能假装仍是连续测量。

## 复用和署名

本项目自己的上述投影代码按根目录 `LICENSE` 的 MIT 协议提供，版权行是：

```text
Copyright (c) 2026 SHUxBUTTERFLY
Copyright (c) 2026 freeinput contributors
```

复制、修改或分发这部分代码或其重要部分时，应保留该版权声明及完整 MIT 许可文本（包括免责声明）。发布源码可保留随附 `LICENSE`；发布二进制可在随程序提供的第三方许可文件中收录。仅写“MIT”或一个作者名字不能代替完整许可文本。

建议另加这句方便追溯的说明：

> Spatial aiming algorithms derived from FreeInput (Gravity-Ray / AxisSpace / AxisRay), by SHUxBUTTERFLY and FreeInput contributors. Source: https://github.com/butterfly9x9-gif/FreeInput. Licensed under the MIT License.

建议随来源说明保留[项目仓库地址](https://github.com/butterfly9x9-gif/FreeInput)，便于查阅实现、版本和许可证。仓库目前私有，未获访问权限的使用者仍应从分发包获得完整源码许可。地址展示属于建议，不新增 MIT 之外的使用条件。

这句产品说明和界面展示属于建议；现有 MIT 协议不强制使用 FreeInput Logo、不强制弹出署名，也不要求对方开源整个项目。其他模块引用的第三方代码仍须分别遵守其许可证。不要把 MIT 代码许可扩大解释为对独立数学推导的强制署名要求。

依据：[本项目 LICENSE](../LICENSE)、[OSI MIT 原文](https://opensource.org/license/mit)。本文解释的是仓库当前实现，不声称这些数学运算本身为独占发明。
