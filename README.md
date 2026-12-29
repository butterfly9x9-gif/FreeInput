English · [简体中文](README.zh-CN.md)

# FreeInput

**Your inputs. Your choices.** FreeInput maps controller buttons, sticks, triggers, touch and motion to a keyboard, mouse or virtual controller on Windows.

**Windows x64 · [Installer](https://github.com/butterfly9x9-gif/FreeInput/releases/download/v0.2.0/FreeInput-0.2.0-Setup-x64.exe) · [Portable ZIP](https://github.com/butterfly9x9-gif/FreeInput/releases/download/v0.2.0/FreeInput-0.2.0-Portable-x64.zip) · [All 0.2.0 downloads and checksums](https://github.com/butterfly9x9-gif/FreeInput/releases/tag/v0.2.0)**

[Quick start](docs/START-HERE.md) · [Install & recover](docs/INSTALLATION.md) · [Release notes](docs/RELEASE_02.md) · [Report an issue](https://github.com/butterfly9x9-gif/FreeInput/issues)

Requires WebView2. Extract the full portable ZIP before running `FreeInput.exe`. Upgrading from 0.1? Stop mapping, exit the app and back up your profiles first. The interface is currently in Chinese.

![The action dial connects the left trigger to the right mouse button through Aim](docs/screenshots/orbit-actions.png)

## What changed from 0.1 to 0.2.0?

**Keep your controls when you switch games.** In 0.1, selecting the left trigger and the right mouse button created a mapping. In 0.2.0, you can give the action a name, such as **Aim**. If a second game uses a different key to aim, choose Aim in its profile, reuse the left trigger and change the output. The first game's profile stays intact.

| Task | 0.1 | 0.2.0 |
|---|---|---|
| Make a binding | Choose both endpoints in the workspace | Start with the controller, the game's controls or an action. Quick mapping can pair a controller button and a keyboard key pressed together |
| Set up another game | Adapt an existing profile or mapping | Capture the game's key table, review the locally recognized rows and reuse saved action settings |
| Tune a control | Open its mapping settings | Right-click the control, drag a boundary or curve point and compare the signal before and after processing |
| Tune motion aiming | Configure aiming and output in a motion mapping | Process and project motion on the input side, calibrate turns per game on the output side and load custom filters in 3D or 2D |

[0.1 downloads](https://github.com/butterfly9x9-gif/FreeInput/releases/tag/v0.1-preview.2) · [0.1 guide](docs/V1-README.md) · [Upgrade and backup](docs/INSTALLATION.md)

## Start with a game action

Choose a starting point based on what's in front of you.

| Starting point | View |
|---|---|
| A controller you want to customize | **Input first · 输入优先** — Pick an action, click a control and right-click for timing, travel or regions. |
| A game's controls menu | **Output first · 输出优先** — Pick keyboard, mouse or virtual pad controls. You can also capture a key table and review the recognized rows. |
| A partially configured profile | **Actions · 行为** — Turn the dial to compare both ends of each binding and fill in the gaps. |

All three views edit one profile. Reuse actions across games while keeping bindings and parameters specific to each profile. Add “Fire” as an alias of “Shoot” to recognize both names on key tables. “Pick up” and “Interact” can remain separate actions even when both use E.

## Try one mapping

1. Use Windows x64 with WebView2 Evergreen. Open the desktop app and check your controller and profile. Saved layouts can also be edited offline.
2. Select Jump, bind A as the input and Space as the output. Alternatively, enable quick mapping, hold and release both keys together, then check the action.
3. Review the action. Pink marks current bindings. Pale pink marks saved candidates. A unique compatible and available choice can fill the other end automatically. You decide between competing choices.
4. **Edits save automatically.** Click the **启动映射** chip to start, review skipped actions and device prompts, then switch to the game. Returning to FreeInput pauses output. Click **停止映射** or pull the chip to the right to stop.

Usage history learns from successful sessions. Live tuning updates the current session's record. Different settings made after stopping can become a separate record next time. You can also explicitly import output candidates into the action library.

[Quick mapping & offline recognition](docs/START-HERE.md) · [Local data, permissions & diagnostics](docs/DATA-AND-PRIVACY.md)

## Why should tuning a controller feel like playing a game?

We once tried to build an instrument you could operate with a mouse. Our first motion panel grouped settings into forms. In a later cassette-futurist prototype, we gave the knobs tick marks, the switches a physical throw and the panel a built-in scope. You could turn the controller in your hands and watch the signal change. We loved that instrument.

Then we pictured someone launching a game and noticing a little jitter in the crosshair. You want to try a small adjustment and see how it feels. A professional tool often asks you to learn its controls first. A game invites you to pick up the controller and experiment. Those two expectations were pulling us in different directions.

| 0.1 · Settings panel | Cassette-futurist prototype | 0.2.0 · Focus on the control |
|:---:|:---:|:---:|
| [![Original motion settings](docs/screenshots/gyro-en.png)](docs/screenshots/gyro-en.png) | [![Physical dials and a built-in scope](docs/screenshots/gyro-cassette-prototype.png)](docs/screenshots/gyro-cassette-prototype.png) | [![Adjusting a 3D deadzone on the controller](docs/screenshots/orbit-gyro.png)](docs/screenshots/orbit-gyro.png) |

In 0.2.0, right-click the gyroscope on the controller to zoom in. Drag a handle on the sphere, then turn the controller to see how much small movement the deadzone absorbs. Try it again until it feels right.

We kept our favorite parts of the instrument. Follow a sample from the six raw axes through 3D processing, projection and 2D processing. Compare the signals before and after each step. You can even write your own filter.

**Get back to the game in a minute, or spend the evening studying a single turn.** We wanted to leave that choice to you.

## Tune the controls

![Adjust the gyro dead zone on the 3D display or with the dial](docs/screenshots/orbit-gyro.png)

- **Buttons and axes** · Assign presses, double taps, holds, chords and releases. Map different trigger ranges to different actions.
- **Sticks and touch** · Adjust direction and active regions. Each touch region has one type, with its own gestures, swipe directions or continuous movement. Group keyboard direction keys for two-dimensional movement.
- **Motion** · Inspect six raw axes, tune 3D processing, choose a projection and adjust the 2D signal. Drag handles in the preview or use the physical-style controls. Calibrate mouse camera movement on the output side.
- **Profiles and devices** · Keep variants for different controllers in one game profile. Bindings determine which outputs are needed. Device features depend on firmware, connection and mode.

See [FreeHid device coverage](sdk/hid/README.md). To write a custom motion filter, open the filter library for the API 1 template or start with [low-speed smoothing](sdk/mapping/examples/low-speed.fifilter) and [vertical smoothing](sdk/mapping/examples/steady-y.fifilter).

## Build your own client

The C++ backend runs independently of the desktop UI. FreeHid translates device protocols. FreeInput reads standard HID descriptors and reports. Stick and touch processors are separate. Shared direction and region rules consume processed signals.

[Build instructions](docs/BUILDING.md) · [Mapping and replay SDK](sdk/mapping/README.md) · [Windows runtime](sdk/runtime/README.md) · [Spatial aiming](docs/SPATIAL_AIM.md) · [Candidate builds](docs/ORBIT-RELEASE.zh-CN.md)

Developed by **SHUxBUTTERFLY** and contributors. FreeInput's own code is licensed under [MIT](LICENSE). See [third-party notices](docs/THIRD_PARTY.md) for component licenses.
