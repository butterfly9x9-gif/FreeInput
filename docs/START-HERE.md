# Getting started with FreeInput Orbit

[简体中文](START-HERE.zh-CN.md) · [Release notes](RELEASE_02.md) · [Data & permissions](DATA-AND-PRIVACY.md) · [Licenses](THIRD_PARTY.md)

The preview UI uses Chinese labels. The labels below match the controls on screen.

## First run

1. Use Windows x64 with Microsoft Edge WebView2 Evergreen Runtime. The full build includes .NET and offline OCR. Start the installed app from the Start menu or extract the **entire** portable folder and run `FreeInput.exe`.
2. The default launcher requests elevation. For editing, use **普通权限编辑** or `FreeInput.exe --standard`. Signing in under another Windows account changes the data directory.
3. Connect your controller. Check the device above the artwork and the profile at the upper right. Press a physical button to check its on-screen response. You can also edit a saved layout while disconnected.
4. **设置 → 诊断** opens settings for diagnostics, including **查看详情** (details) and **驱动管理** (drivers). Setup leaves driver installation to you. Keyboard and mouse output can work without a virtual pad. Review any prompts for device hiding or virtual device setup before starting.

## Example · Press A to jump

Suppose the game uses Space to jump. Try a spare profile first.

1. In **输入优先** (input first), select **跳跃** (jump) on the dial or add it with **新建行为**. Click A if it is unbound. Clicking a bound control again removes the binding.
2. Switch to **输出优先** (output first), keeping the same action selected. If needed, select **键盘** and bind Space. You can also start with the output.
3. Open **行为** (actions). Confirm A on the left and Space on the right. Pink means currently bound, pale pink marks a saved candidate, and yellow indicates selection or interaction. A unique compatible choice may already be filled in. Resolve ambiguous choices manually.
4. Edits save automatically. Click the **启动映射** chip, review any skipped actions and device prompts, then switch to your game. Output pauses when FreeInput regains focus. Click **停止映射** or pull the chip to the right to stop. If **重试释放** appears, retry release and confirm the session has stopped before exiting.

Ordinary editing leaves usage history unchanged. A successful session learns active bindings. Live adjustments update that session's record. A different setting made after stopping can become a separate record at the next successful start. Explicit library imports can also save output candidates.

## Use A to buy items in a shop

1. Keep A → Jump → Space on the base layer (基础层). Click the layer name next to the profile and choose 新建操作层. Name it Shop.
2. Pick the left trigger and 按住生效 (hold). Click 创建并编辑. Choose 新建行为 in the 添加行为 dialog and enter Buy. Bind A as input and E as output if your game uses E to buy items.
3. Start mapping. Hold the trigger past its threshold and press A to send E. Release the trigger and press A again to send Space. You control when the layer activates. For a toggle, choose 按下切换.
4. The arrows next to your profile change the layer you edit. 本配置 lists actions configured on that layer in this profile. 全部 includes its library across profiles. Use 添加行为 → 已有行为 to select several actions. Move transfers their bindings. Share keeps the originals and gives each destination its own settings. You can also click the yellow action name to manage layers.

The base layer runs only when no other layer is active. Unassigned controls and ranges stay empty. Share Move with Shop if you want to keep moving there. Click the layer name and turn on 显示基础层 to compare bindings in a read-only view. Several layers can run at once. If two active layers bind A to Space and E respectively, pressing A sends both keys.

Quick Mapping uses the selected layer. Each captured row can target a new or existing layer. Choose 共用到多层 to edit one row per layer. Input and output presets are recalled separately within each layer. If several compatible choices remain, pick one manually.

## Faster setup

- **整套映射** (whole-controller mapping) pairs available controls by position. In Output First, select a virtual controller and enable it for the current layer. Middle-click to disable or restore an individual route. Right-click to inspect the default. Editing its parameters creates a separate action. Existing explicit bindings take priority.
- **Controller to controller.** Turn on Quick Mapping, hold a button, squeeze a trigger or push a stick, then click the target on the virtual controller. Use one input at a time. Review the options if multiple actions match.

- **快速映射** (quick mapping) pairs a controller key with a keyboard or mouse button. Hold both, then release them. Click on empty space for mouse input. Review ambiguous matches. Set stick directions, touch and motion in their respective details.
- **截取按键表** (capture bindings) opens a floating tool. In the game, use F8 by default or the toolbar to select action names and key bindings. Press F8 again to draw a new box or click 沿用选区 to capture the same area. Review names, aliases and keys. Choose **应用到本配置** to apply to this profile or **只存入当前层行为库** to save candidates. Game-side hold instructions stay with the game. Review missing inputs under **行为**.

## Tuning and troubleshooting

For gyro calibration, leave the controller still on a stable surface for about 10 seconds after connecting it. Check **Settings → Gyroscope**. If the camera still drifts at rest, choose **Recalibrate** and keep the controller still for about 3 seconds. The gyro monitor uses the same calibration. Reconnecting starts a new measurement. Raw passthrough keeps the original sensor readings.

Right-click for details, middle-click for control settings and press Esc to return. Mouse assignments are customizable. To aim with gyro, check the raw sensor and projection, then use **视角移动** in mouse output. For WASD, group direction keys on the output keyboard, check their directions and bind the group to the stick's movement action.

- **No output** · Check the selected profile, controller, both sides of the action and the startup report. Focus the game. Browser previews cannot send live output.
- **Double input** · Check whether the physical pad is also visible to the game. Stop before checking HidHide in **设置 → 诊断 → 驱动管理**.
- **Visibility after a crash** · Reopen FreeInput and look for **上次会话待恢复**. Check the actual devices and application list in the configuration tool before acknowledging recovery. Keep the recovery journal intact.
- **OCR mistakes** · Try windowed mode or import an image. Correct or deselect rows before confirming.
- **Report a problem** · Use **设置 → 诊断 → 查看详情 → 导出诊断**. [Redact the report](DATA-AND-PRIVACY.md), then include your build, connection, steps and expected result in an [issue](https://github.com/SHUxBUTTERFLY/FreeInput/issues).
