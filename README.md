English | [简体中文](README.zh-CN.md)

# FreeInput

**Your inputs. Your choices.**

FreeInput is a free, open-source controller remapper for Windows. It turns inputs from different devices into configurable controls, letting you combine buttons, sticks, touchpads, and gyro motion and map them to keyboard, mouse, or virtual controller output.

We want players to make fuller use of the hardware they own and decide how their inputs are interpreted, adjusted, and used.

**Free to use.**  
**Free to modify.**  
**Free to play.**

Developed by **SHUxBUTTERFLY** and contributors.

**[Download the 0.1 preview](https://github.com/butterfly9x9-gif/FreeInput/releases/tag/v0.1-preview.2)** · **[Report an issue](https://github.com/butterfly9x9-gif/FreeInput/issues)** · **[FreeHid](https://github.com/butterfly9x9-gif/FreeHid)**

## Project status

The current version is **0.1, a public testing preview**. Testing and feedback are welcome.

The main mapping features are usable, while device compatibility is still being verified. The device support list in Settings distinguishes hardware-tested entries from entries without hardware testing and includes relevant usage notes.

Hardware-tested means there is a test record for the device; it does not mean every firmware version, connection method, or feature combination has been verified.

The current installer is not commercially code-signed, so Windows may display an unknown-publisher or reputation prompt. Download from this repository's Releases and check the download against the supplied SHA-256 file. The installer does not automatically install system drivers; environment setup is confirmed separately in the app.

## Interface preview

Screenshots from an isolated example workspace in the first 0.1 preview. Device values and profiles are illustrative; these images are not hardware-test evidence. See the [preview 2 changes and verification](docs/RELEASE_01_PREVIEW_2.md) for the latest mapping and layout updates.

![FreeInput dashboard](docs/screenshots/dashboard-en.png)

<details>
<summary>Gyro aiming interface</summary>

![FreeInput gyro aiming](docs/screenshots/gyro-en.png)

</details>

## Why FreeInput exists

This project grew out of years of playing games with controllers and gyro aiming.

Button remapping, deadzones, and response curves matter. We also care about two questions that come before mapping:

**Can software access everything the device provides? How does it interpret the player's actions?**

A controller with extra rear buttons may require the manufacturer's software to turn them into duplicates of existing buttons before other software can use them. Gyroscopes, touchpads, and unusual controls can also be limited by protocol and software support.

Even when input can be read, its interpretation changes the experience. A gyroscope measures rotation in three dimensions, while games usually need two-dimensional aiming. The same hand movement can produce different camera movement depending on the reference space and processing method.

FreeInput aims to work on both sides:

- **Access more of the input**, preserving the independent controls and data that devices actually provide.
- **Make input interpretation explicit**, so players can choose, adjust, and understand how their actions work.

## What “free input” means to us

### Players decide what controls do

An extra button can become an independent action or work in combination with other inputs. Two independent axes can be organized into a stick, a group of buttons can form a D-pad, and control names and categories can reflect how they are used.

We want configuration to follow the capabilities a device exposes, without requiring every device to fit one fixed layout first.

That includes older hardware: even if a control's physical name is not yet known, a reliably readable input should be available to the player wherever possible.

### Support today's games while leaving room for more inputs

Established controller layouts give devices and games a common language. FreeInput continues to support those output formats.

At the same time, the input side should accommodate more controls and sensors. Players can translate richer input into actions existing games accept, while future applications that support those capabilities should have the opportunity to use them directly.

**The output limitations of existing games should not be a reason to discard hardware capabilities at the input layer.**

### Open enough to reuse independently

For FreeInput, openness means both free access to the software and modules that other projects can reuse.

Controller protocol translation has been extracted into [FreeHid](https://github.com/butterfly9x9-gif/FreeHid). The [spatial projection algorithms](docs/SPATIAL_AIM.md) also have independent function entry points and mathematical documentation.

We want other projects to inspect, compare, modify, and use these implementations without adopting all of FreeInput.

## Gyro: from 3D motion to 2D aiming

Gyro aiming is a central area of exploration in FreeInput.

We care about more than sensitivity:

- How should movement map to aiming when a controller is held flat, upright, or rolled sideways?
- Which rotations should contribute to horizontal or vertical movement?
- How can unwanted disturbance be reduced while preserving deliberate fine adjustments and quick reversals?
- Which processing settings can carry over when the output method changes?

### Three spatial mapping approaches

FreeInput currently provides three spatial projections:

| Mode | Horizontal aiming | Vertical aiming | Main trade-off |
|---|---|---|---|
| **Gravity-Ray** | Component of all three axes' rotation around reference vertical | Change in the aiming ray's elevation | Interprets motion using overall orientation; multiple local axes can contribute when rolled sideways |
| **AxisSpace** | Local Y/Z blend weighted by current tilt | Local X-axis rotation | Keeps a direct local-pitch relationship and excludes X-axis contribution to horizontal output |
| **AxisRay** | Same as AxisSpace | Same as Gravity-Ray | Combines Y/Z horizontal projection with ray-elevation change |

They behave similarly for some movements near a level orientation, but differ with sideways roll, larger pitch angles, and compound rotations.

We want these differences to be understandable, comparable design choices rather than unexplained “feel modes.”

These are names for implementations within this project, not claims of established mathematical novelty or universal superiority. For example, after aligning coordinates, units, and orientation input, AxisSpace's core projection corresponds to Player Space with a relaxation factor of 1.

Early playtesting has provided useful feedback, but does not replace systematic comparison. We welcome reviews of the definitions, boundary behavior, and practical aiming feel. See the [spatial aiming documentation](docs/SPATIAL_AIM.md) for formulas, code locations, and reuse details.

### Separate motion interpretation, filtering, and output

FreeInput separates these concerns:

**Device measurement → Spatial projection → 2D filtering and response shaping → Output adaptation**

The spatial algorithm determines how controller movement becomes horizontal and vertical aiming. Filtering, deadzones, reduction, acceleration, and sensitivity then shape that aiming signal. Output adaptation converts the result into data the target accepts.

This makes it easier to identify what a setting changes and to compare or reuse individual modules.

For orientation processing, the current sample's aiming increment comes from measured rotation. Subsequent gravity correction of the orientation estimate is not directly emitted as a new player movement.

### Preserve the movement the player intends

Our filtering goal is to reduce unwanted disturbance while preserving deliberate fine movement, reversals, and quick stops.

Slow movement is not necessarily tremor, and a reversal is not necessarily noise. We aim to use motion over time to guide processing, rather than simply pursuing a smoother curve.

The practical results still need testing with real players and different hardware. Players also need to choose their own balance between filtering strength, responsiveness, and small-movement preservation.

### Work toward consistent aiming settings

We want mouse output, virtual IMU output with the appropriate inverse mapping, and future stick output with game-response calibration to share as much of the same aiming processing as possible.

This is an architectural goal, not a claim that identical feel has already been achieved in every game:

- Mouse output needs correct counts/360 calibration and game settings.
- Virtual IMU output needs to match the receiving application's spatial processing and parameters.
- Stick output is also constrained by the game's response curve, acceleration, and maximum turn speed.

The automatic game-angle calibration plugin remains experimental and is not included in the initial 0.1 release.

## Features

### Basic mapping

- Keyboard, mouse, and virtual controller output;
- Button presses, holds, double presses, combinations, and related behaviors;
- Stick and trigger deadzones and response curves;
- Whole-stick or individual-axis selection, directional regions, and additional outer-ring mappings;
- Single Flick, Flick Stick, and camera recentering.

### Motion and touch

- Gyro-to-mouse, gyro-to-stick, and virtual IMU output;
- Motion-data passthrough between compatible devices;
- Spatial mapping, filtering, acceleration, and horizontal/vertical scaling;
- Gyro enable/disable controls, stationary calibration, and directional rotation gestures;
- Touch regions, swipe mappings, and live contact display;
- Touch-data passthrough on supported targets.

### Configuration and interface

- Live physical-input and mapped-output monitoring;
- Control layout editing, renaming, categories, and grouped widgets;
- Saved custom layouts and layout selection;
- Profile saving, duplication, import, and export;
- Automatic saving and compilation by default, with explicit application to the running session;
- English/Chinese UI and dark, light, and monochrome themes;
- Environment checks, readable diagnostic summaries, and one-click export.

## Inputs and outputs

Implemented input families include Sony, Nintendo, Xbox, selected GameSir and Flydigi enhanced protocols, Luna, Stadia, and generic HID paths.

Available controls depend on the model, firmware, connection, and operating mode. See the in-app device support list, [capability notes](docs/CAPABILITIES.md), and [GameSir/Flydigi compatibility notes](docs/CONTROLLER_FAMILIES.md).

Virtual controller targets are:

**Xbox 360 · Xbox One · Switch Pro · DualSense Edge · DualShock 4 · Switch 2 Pro · None**

“None” means no virtual controller is created; configured keyboard and mouse output can still be used.

The game or receiving application must support the selected output protocol and features. Creating a virtual device does not mean the game will use all its capabilities.

## Getting started

1. Download and install FreeInput from [Releases](https://github.com/butterfly9x9-gif/FreeInput/releases/tag/v0.1-preview.2), then connect your controller.
2. Follow the component setup prompts in **Diagnostics → Runtime environment**.
3. Select a physical input, output target, and profile in the workspace.
4. Create mappings and check the controls in the input monitor.
5. Choose **Apply and start** and confirm to start mapping.

Automatic saving is enabled by default. Apply changes explicitly to update a running mapping session.

Gyro can be used before stationary calibration finishes. Complete calibration when prompted to help reduce drift caused by sensor bias.

### Runtime environment

The current application targets **Windows x64**:

- The interface uses WebView2, with setup guidance if it is missing.
- The .NET runtime is included with the application.
- Virtual controller output requires the corresponding drivers.
- HidHide manages physical-device visibility to reduce duplicate input.

Component status and setup actions are grouped in **Diagnostics → Runtime environment**. See [environment setup](docs/ENVIRONMENT_SETUP.md) and [installation and version recovery](docs/INSTALLATION.md).

## FreeInput and FreeHid

The two projects work toward the same goal:

**FreeHid makes inputs discoverable; FreeInput makes them usable.**

FreeHid handles protocol translation and standard HID data representation. FreeInput provides an interface, mapping logic, and output paths that put those inputs to use.

Starting with a usable tool and a reusable library, we hope to make open input something other developers, hardware manufacturers, and players can try.

Longer-term directions include more input devices, better validation of spatial algorithms and filtering, and reuse of portable modules in other hosts. The current release is a Windows application; other forms remain future exploration.

## Feedback and contributions

We welcome [bug reports](https://github.com/butterfly9x9-gif/FreeInput/issues), device testing, documentation, translations, and mathematical or practical feedback on spatial aiming.

Please include the application version, controller model, connection method, operating mode, output target, and reproduction steps. Diagnostic exports can help; inspect them first and remove information you do not want to make public.

Protocol tests, hardware tests, and in-game experience tests are recorded separately. We aim to make clear which behavior is confirmed and what still needs verification.

## Development and license

Input protocols, the mapping core, spatial algorithms, platform integration, and UI are organized separately. The complete Windows build entry point is `tools/build.ps1`; see [building from source](docs/BUILDING.md) for dependencies and steps.

FreeInput-owned code is licensed under [MIT](LICENSE), with copyright held by **SHUxBUTTERFLY** and the respective contributors. Third-party code and components retain their own licenses and notices.

Thanks to HIDMaestro, SDL, OpenController, ExtendInput, and the gyro community's public research and practical work.

SDL is a reference for parts of the protocol implementation, not a FreeInput runtime dependency. See the [protocol sources and notices](third_party/controller_protocols/README.md).

Filter design decisions, equations and comparative feedback are recorded in the [filter design history](docs/FILTER_DESIGN_HISTORY.md).
