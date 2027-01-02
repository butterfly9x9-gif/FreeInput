English · [简体中文](README.zh-CN.md)

# FreeInput

**Switch games. Keep the way you aim.**

FreeInput is a free, open-source controller mapper for Windows. Move with a stick, turn the controller to fine-tune your aim, or swipe the touchpad to switch weapons. Your game can receive keyboard, mouse or virtual controller input.

**[Download installer](https://github.com/SHUxBUTTERFLY/FreeInput/releases/download/v0.2.4/FreeInput-0.2.4-Setup-x64.exe) · [Portable ZIP](https://github.com/SHUxBUTTERFLY/FreeInput/releases/download/v0.2.4/FreeInput-v0.2.4-win-x64.zip)** Windows x64 · [0.2.4 release and checksums](https://github.com/SHUxBUTTERFLY/FreeInput/releases/tag/v0.2.4)

**New in 0.2.4 · Whole-controller mapping.** Want to play with a different controller layout and change just two buttons? Choose a virtual controller in Output First (输出优先) and turn on 整套映射. FreeInput pairs supported controls by position. The action wheel stays clear for the actions you customize. [Release notes](docs/RELEASE_02.md#english)

**Try remapping A.** With Quick Mapping (快速映射) enabled, hold A on your physical controller and click the button you want the game to receive. Right-click a control to tune it. Simply opening its settings leaves the default mapping intact. Whole-controller mapping is opt-in for each layer and stays off in existing profiles.

**Try action layers.** Press A to jump. Hold the left trigger in a shop and A buys an item. Release the trigger and the next press jumps again. You can also give gyro aiming different settings for hip fire and aiming down sights. [Try a layer](docs/START-HERE.md#use-a-to-buy-items-in-a-shop)

[Quick start](docs/START-HERE.md) · [Four weeks of design](#four-weeks-four-takes-on-gyro-aiming) · [Install and upgrade](docs/INSTALLATION.md) · [Release notes](docs/RELEASE_02.md) · [Report an issue](https://github.com/SHUxBUTTERFLY/FreeInput/issues)

**Left trigger → Right Mouse** works. Come back to that binding a month later, though. Was it for aiming down sights, blocking, or raising binoculars?

In 0.2.0, you name the **action** in the middle. Now the same binding reads **Left trigger → Aim → Right Mouse**.

The next game uses Left Alt to aim? Pick Aim on the dial and change the right side in the new profile. Your left hand can keep doing what it knows. Your first game keeps its settings.

![Three views of Aim. The L2 trigger, the action dial and the right mouse button take turns in the center.](docs/screenshots/orbit-aim.gif)

*Follow the pink trigger and mouse button. Both appear beside Aim (瞄准) in the middle view. The 0.2.0 interface is in Chinese. The [English guide](docs/START-HERE.md) includes the labels you'll see on screen.*

## Map your first action

1. **Input first (输入优先)** Connect a controller. Squeeze the left trigger and watch the trigger on screen move with it. Pick Aim on the dial and left-click the trigger to bind it.
2. **Output first (输出优先)** Choose Mouse (鼠标) and left-click the picture of the right mouse button. If it's already bright pink, it's bound. Clicking it again will unbind it.
3. **Actions (行为)** Check that you see **L2 → Aim → Right Mouse**. You can also start here, pick an action and fill in either side first.

**Edits save automatically. When you're ready to play, slide the chip left into its slot like a game cartridge.**

<p align="center"><img src="docs/screenshots/orbit-cartridge.gif" width="590" alt="Slide the chip in to start mapping. The lights come on. Pull it out to stop."></p>

A click works too. Review any device prompts and skipped actions. Once the lights come on, switch to the game. Output pauses when you return to FreeInput so you can adjust things. Pull the chip to the right or click Stop (停止映射) to end the session.

Just pairing two buttons? With Quick Mapping (快速映射) on, hold A and Space together, then release both. FreeInput looks for a matching action. You can also create one and call it Jump.

## Four weeks, four takes on gyro aiming

About four weeks separate the [first 0.1 preview](https://github.com/SHUxBUTTERFLY/FreeInput/releases/tag/v0.1-preview.1) and [0.2.0 Orbit](https://github.com/SHUxBUTTERFLY/FreeInput/releases/tag/v0.2.0). Here's how the same task looked along the way. The middle two designs were working prototypes. Click any image to see it at full size.

| ① 0.1 · Spatial aiming | ② The cassette futurism prototype |
|:---:|:---:|
| [<img src="docs/screenshots/gyro-en.png" width="420" alt="The dedicated spatial aiming page with grouped settings under the preview">](docs/screenshots/gyro-en.png) | [<img src="docs/screenshots/gyro-cassette-prototype.png" width="420" alt="The instrument prototype with a built-in display, physical switches and dials">](docs/screenshots/gyro-cassette-prototype.png) |
| **③ Early Orbit · The controller stays in view** | **④ 0.2.0 · Drag the graph itself** |
| [<img src="docs/design/figures/flow-open.png" width="420" alt="Early Orbit with the gyro between two floating panels">](docs/design/figures/flow-open.png) | [<img src="docs/screenshots/orbit-gyro.png" width="420" alt="Orbit brings the 3D dead zone and its controls together beside the gyro">](docs/screenshots/orbit-gyro.png) |

### What you could already do in 0.1

In the [original workspace](docs/screenshots/dashboard-en.png), you chose a controller and an output device. You could remap buttons, create chords, edit stick curves, bind the outer ring separately and divide up the touchpad. Gyro aiming already offered spatial projection and filtering, with output to a mouse, a virtual stick or a virtual motion sensor.

One question kept us busy. **If you turn the controller to the left, should the crosshair travel the same way when you're holding the controller flat and when you're leaning it sideways?** You can still [compare the three projections](docs/SPATIAL_AIM.md) and [explore the original feature set](docs/V1-README.md).

The next day's [second 0.1 preview](https://github.com/SHUxBUTTERFLY/FreeInput/releases/tag/v0.1-preview.2) connected the two ends as soon as you picked them. Another change was easiest to appreciate during a very slow turn. Some controllers send several motion samples in a single report. FreeInput processed those samples in order and carried fractions of a mouse count forward. Tiny adjustments in the same direction could add up to visible movement. [More on sample timing and chords](docs/RELEASE_01_PREVIEW_2.md)

### How the instrument found its way into the controller

We wanted tuning to be fun in its own right. Our **cassette futurism prototype** was a control deck with graduated dials, switches that moved and a recessed screen. Turn a knob and the dead zone changed shape. You could set the controller down, replay the same movement and see exactly what one notch had changed.

We loved the instrument. We also wanted you to be able to steady a shaky crosshair without learning to operate the whole thing. In **early Orbit**, the gamepad itself became the way into the settings. Right-click the gyro and the camera moved closer. Nearby buttons faded and two panels opened beside it. Now you knew what you were adjusting, but your eyes still had to travel from a knob on the far left to a graph on the far right.

In **Orbit 0.2.0** we put the dial beside the graph, then made the graph itself a control. Drag the pink point on the sphere to resize the dead zone. Tilt the controller a little. Compare the signal before and after processing. Did the jitter disappear? Can you still make that tiny correction you meant to make?

That idea spread to the rest of the app. Press a physical button and its on-screen cap sinks. Switch to Actions and the controller and mouse slide aside to make room for the dial. Slot in the cartridge and go play. **In a game, you learn what a control does by trying it. We wanted setting up a controller to feel that way too.**

## What carries over to the next game?

Suppose you hold X to pick things up. The new game uses F where the last one used E. This time, start with the game's controls.

1. Choose **Capture bindings (截取按键表)**, open the game's settings and use F8 to select the action and key columns. Recognition runs locally. You can capture more pages before importing.
2. Check **Pick up → F** in the preview and apply it to this profile (应用到本配置). Give Shoot an alias like Fire to match another game's wording. Pick up and Interact can keep separate controller bindings even if the game uses E for both.
3. Open Actions. FreeInput can suggest **Hold X**, right down to the hold duration. Pale pink marks a saved option. Bright pink marks a current binding. When compatibility and other assignments leave one available match, FreeInput can fill it in. If several choices remain, you decide. This works in either direction.

**Your actions remember how you play. Your profile says what to use this time.** Try ten settings before starting and only the one that actually runs enters your history. Live adjustments update that session's record. Stop, change the gesture and start again to teach FreeInput another option. You can also explicitly save output suggestions with the library-only import (只存入行为库).

Play the same game on two controllers? Keep a version of the profile for each. FreeInput matches the connected device, and you can edit a saved layout with the controller unplugged.

[Quick mapping and local OCR](docs/ORBIT_QUICK_MAPPING.zh-CN.md) · [Data and permissions](docs/DATA-AND-PRIVACY.md)

## More ways to play

By default, left-click to bind or unbind, right-click to tune, middle-click for control settings and press Esc to return. You can give an independently reported back button its own action, rename and move controls, split a stick or combine two axes. Available controls depend on the [device, firmware and connection](sdk/hid/README.md).

| What you want | How to set it up |
|---|---|
| Tap to reload, hold to interact | Give a press, double tap, hold, chord or release its own action. Adjust the timing and test whether a press should fire immediately or wait for other gestures. |
| Squeeze to aim, pull farther to fire | Set two trigger ranges. Extend Aim all the way to the end so it stays active when you reach Fire. Individual axes support ranges too. |
| Walk with the stick, sprint at the edge | Bind the whole stick to Move and its outer ring to Sprint. For keyboard games, group WASD or four keys of your choice with 组合方向按键. A diagonal can press two keys together. |
| Move on the left of the touchpad, swipe to change weapons on the right | Set one region to a virtual stick and the other to directional swipes. Each region has one type. Other choices include touch, physical press and absolute position. Compatible devices also support raw touch passthrough. |
| Turn to aim, tilt to lean | Use continuous rotation for the camera. Bind left and right tilt to separate lean actions. Both share the posture settings, while camera aiming keeps its own tuning. |

### A closer look at aim

You can bind aiming down sights and moving the camera separately. Give the gyro an action called Look. On the input side, inspect the raw six axes, tune the 3D motion, project it onto two axes and adjust the resulting 2D signal. On the output side of Look, choose Camera movement (视角移动) for the mouse and calibrate the mouse counts for one full turn in the game. You can keep the way FreeInput interprets your wrist movement and adapt the turn distance to each game.

Hand tremor and a deliberate correction can be equally small. Our early filter looked at a fixed number of samples. At twice the sampling rate, ten samples cover half as much time. We switched to a time window. Move slowly in one direction, then wobble back and forth over the same total distance. Where did you end up relative to where you started? **WDP** uses that difference as one clue. **PEAKSTOP** looks at the slowdown as you stop a fast turn. The [filter design history](docs/FILTER_DESIGN_HISTORY.md) walks through both designs and the replay tests.

Click the custom shaping link below a gyro processing stage or below 二维整形 for a stick or paired axes. The 自定义 tab appears when you add your first script. Try [opposite-direction gain](sdk/mapping/examples/opposite-aim.fifilter) to turn faster when strafing against your aim, or [trigger precision](sdk/mapping/examples/stick-precision.fifilter) to reduce stick travel as you squeeze the left trigger. The [Lua guide](docs/CUSTOM_FILTERS.zh-CN.md) covers the read-only controller snapshot and generated parameter controls.

## Installation and development

- Windows x64 requires WebView2 Evergreen. Extract the entire portable ZIP before running `FreeInput.exe`. The installer is unsigned. Download it from the release linked above and check the SHA-256 hashes. The default launcher requests administrator access. For editing, use `FreeInput.exe --standard`.
- FreeInput checks the drivers required by your profile at launch and opens Driver Management if needed. To check again, go to 设置 → 诊断 → 驱动管理. The startup check never installs drivers. Before upgrading, stop mapping, exit the app and back up your profiles. Keep 0.1 profiles separately. See [installation and recovery](docs/INSTALLATION.md).
- **Building your own client?** The C++ backend runs independently of the desktop UI. FreeHid translates device protocols. FreeInput reads standard HID descriptors and reports. Sticks and touchpads have separate processors and share direction and region rules. Start with the [mapping and replay SDK](sdk/mapping/README.md) and the [Windows runtime](sdk/runtime/README.md).

[Build instructions](docs/BUILDING.md) · [Packaging](docs/ORBIT-RELEASE.zh-CN.md) · [MIT license](LICENSE) · [Third-party notices](docs/THIRD_PARTY.md)

**Free to use · Free to modify · Free to play**

Developed by **SHUxBUTTERFLY** and contributors.
