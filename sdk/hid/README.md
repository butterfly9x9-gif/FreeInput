English | [简体中文](README.zh-CN.md)

# FreeHid

**Let devices describe their inputs. Let software discover more possibilities.**

FreeHid is a controller input-protocol translation library written in C++20.

It translates supported device protocols into **standard HID Report Descriptors and corresponding binary Input Reports**, giving consumers a consistent way to discover and read controls.

The project originated in [FreeInput](https://github.com/butterfly9x9-gif/FreeInput). It is maintained by **SHUxBUTTERFLY** and contributors, with project-owned code licensed under **MIT**.

## Why FreeHid exists

A controller may have extra rear buttons, a gyroscope, a touchpad, a wheel, or other unusual controls, yet third-party software may be unable to read those capabilities independently.

To work with existing games, some inputs must first become existing buttons or stick actions. That solves a compatibility problem, but can also prevent software from distinguishing different physical inputs.

For example, when two rear buttons appear only as duplicates of A and B, software sees A and B without knowing that the player pressed two separate controls.

FreeHid aims to preserve those distinctions wherever possible:

**An independent input exposed by a device should have the opportunity to be used as an independent input.**

Protocol translation is one step toward that goal. We want device-specific parsing to live in shareable modules so other projects can use the capabilities that have already been understood.

## Why self-describing HID

Fixed controller layouts give games and devices a shared convention, but real hardware can offer more kinds of input.

Self-describing HID offers another way to organize data: a descriptor explains which controls are present, how they are encoded, and the ranges, units, and usages that can be explicitly declared.

Software can first discover what a device offers and then decide how to use it.

A consumer might discover:

- Several independent buttons;
- Multiple axes with defined ranges;
- A hat switch;
- Motion-sensor data with known units;
- Or vendor-defined fields that require further interpretation.

For standard fields it supports, software does not need to recognize a familiar controller model or know every physical button label before displaying those controls and making them configurable.

**Discovering a control, naming it, and deciding what it does can be separate steps.**

## The changes we want to enable

### For players: use more of the hardware you already own

Extra controls can retain their independent identities, with the player deciding their purpose. An older controller can be usable as numbered buttons and independent axes even before a polished, device-specific layout exists.

Not knowing whether a button is called M1 or a rear button need not prevent a player from mapping it to an action.

### For developers: reduce duplicated protocol work

When multiple applications need the same device, its parsing, initialization, and capability representation should be maintainable together.

Someone still has to implement device support. Once implemented, the results can be delivered through a consistent descriptor/report interface instead of every application repeating the reverse engineering from scratch.

### For hardware design: leave room for more forms of input

We want new buttons, sensors, and interaction methods to be expressible as the capabilities they actually provide.

Compatibility with existing controller protocols remains valuable. Alongside it, an open capability description can provide another path for software willing to use those inputs.

### For the input ecosystem: connect production with use

Device descriptions alone are not enough; software must consume them.

FreeInput is one practical consumer: it lets users discover controls, arrange layouts, and create mappings. FreeHid is an independent library so other remappers, experimental applications, and device projects can use the same translation results.

Our vision is to gradually lower the cost of using open input, making participation easier for hardware developers, software developers, and players without requiring everyone to replace their whole input stack at once.

## What self-description can and cannot solve

Self-description can help consumers understand declared data structures and standard usages. It does not automatically solve every semantic or compatibility problem.

- Software must support the relevant HID Usage Pages and data types.
- A standard button field does not necessarily specify its printed label or physical location.
- A readable sensor does not mean a game has designed a use for it.
- Vendor-defined fields may still require device-specific interpretation.
- A translator cannot recover information the device does not expose through its current protocol.

For future devices that natively provide suitable standard HID descriptions, we want consumers supporting those fields to discover capabilities directly, reducing the need for model-specific additions.

This is an extensible integration path, not a promise that any device plugged into any application will have every feature understood automatically.

## Data flow
```mermaid
flowchart LR
    A[Controller / 手柄] --> B[Host transport / 主程序通信]
    B --> C[FreeHid protocol parser / 协议解析]
    C --> D[HID descriptor + reports / 描述符与报告]
    D --> E[Consumer / 使用这些输入的软件]
    D -. optional / 可选 .-> F[OS virtual device bridge / 系统虚拟设备桥接]
```


**Device reports → Protocol parsing and capability declaration → Standard HID descriptors and input reports → Consumer**

The integrating application supplies device communication. FreeHid parses data through the appropriate protocol driver and delivers standardized descriptors and reports.

Current outputs include:

- Control types, value ranges, and encoding layout;
- Input reports corresponding to the descriptor;
- Sensor-unit declarations where enough information is known;
- Raw vendor fields whose semantics are not yet established;
- Timing provenance and diagnostics through the relevant interfaces.

Metadata such as timing provenance may be delivered separately rather than entirely within the HID report.

## Implementation principles

### Preserve independent inputs wherever possible

If a protocol provides both an analog axis and a digital button, keep both. Display names and layouts should not silently change field types or collapse distinct inputs into one control.

Grouping them, calling them a trigger, or assigning them the same action belongs in a consumer with the appropriate semantics.

### Describe what is known and preserve the boundary of what is not

Declare units, ranges, and sensor meanings when there is reliable evidence.

Otherwise, preserve raw data or numbered channels. Do not label unconfirmed air-mouse fields as a calibrated gyroscope or guess physical units.

### Keep descriptors and reports consistent

Standardization is useful only if a consumer can correctly parse reports according to their descriptor. Encoding, ranges, capability changes, and initialization state are therefore part of the interface contract.

A connected receiver does not mean its controller is ready. Capability changes cannot be handled by changing a display name while retaining an incompatible report layout.

### Preserve timing and lifecycle information

Motion data needs meaningful timing. Host polling counts must not be treated as sensor sample counts; when no device clock exists, estimated timing must be identified as such.

Disconnections, initialization failures, and capability changes also need explicit handling.

### Remain independent of a particular remapper

FreeHid does not depend on FreeInput's UI, profiles, or mapping engine.

Platform communication and protocol translation are organized separately so integrations can use their own host. A portable design leaves room for other platforms and embedded use; each platform still needs transport implementation and validation.

## Protocol scope

The source currently includes these protocol families:

| Family | Implemented scope |
|---|---|
| Sony | DualShock 4, DualSense, DualSense Edge |
| Nintendo | Switch Pro, Joy-Con, Switch 2 |
| Xbox | Implemented USB, wireless, and Bluetooth input paths |
| GameSir | Specific enhanced interfaces for G7 Pro 8K and Tarantula 8K |
| Flydigi | Implemented legacy/current protocols and selected USB/receiver paths, including Apex 2 input |
| Other | Luna, Stadia, generic HID |

This lists code coverage, not hardware verification of every model, firmware version, or transport. See the [GameSir/Flydigi compatibility notes](docs/CONTROLLER_FAMILIES.md) for those families' specific limits.

### Older controllers and receivers

Some legacy receivers cannot reliably report a model but still deliver valid input reports. Understood data can then be represented as numbered buttons, independent axes, and a hat switch.

For example, some legacy Flydigi receiver paths preserve channel identity and leave naming and layout to the consumer. Motion fields without confirmed physical units remain raw data.

This is a practical use of self-description: reliably parsed capabilities can still be useful when device naming is incomplete.

## Module boundaries

FreeHid provides input-protocol translation. It does not include:

- FreeInput's UI, layouts, or profile editor;
- Button mapping or spatial aiming algorithms;
- Keyboard, mouse, or virtual controller output engines;
- Driver installation or device-hiding tools;
- A platform publisher that registers an OS-visible virtual HID device.

Other projects can consume the library API or descriptor/report stream.

To make an unmodified third-party application discover a new HID device through the operating system, a separate platform bridge or virtual-device implementation is needed.

## Building and integration

These commands are for the standalone FreeHid repository. You need **CMake 3.24+** and a **C++20** compiler. No SDL runtime is required.

```sh
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Basic integration:

1. Implement `DeviceTransport` and `PlatformServices` for your platform.
2. Select/register a `ProtocolDriver` and manage the device through `DeviceRuntime`.
3. Receive descriptors and input reports through `StandardHidSink`.
4. Handle initialization, disconnection, and capability changes.

You can also create a `StandardHidOutput` from a valid, initialized physical frame and call `encode` to generate reports.

For a CMake integration, use `add_subdirectory`, disable `FREEINPUT_HID_BUILD_TESTS`, and link:

```cmake
FreeInput::HidTranslator
```

An example is provided in `examples/standard_hid.cpp`.

The API is currently source-level; a stable binary ABI is not promised. The standalone library and the FreeInput parent project define the same production targets and should not both be added to the same build.

Callback buffers are borrowed only for the callback's duration. Copy them for asynchronous processing.

## References and verification

FreeHid draws on protocol knowledge and parts of implementations from SDL, OpenController, ExtendInput, and other public projects, integrated and modified for its module structure and HID output.

**FreeHid does not link or load SDL and does not require users to install it.**

Sources, versions, modification notes, and licenses are retained in the [third-party notices](third_party/controller_protocols/README.md).

Protocol replay, standard-HID encode/decode checks, and hardware tests are recorded separately. Parsing code or passing automated tests does not replace testing on a particular physical device.

## Contributing

We welcome [device information, protocol fixes, platform integrations, tests, and documentation](https://github.com/butterfly9x9-gif/FreeHid/issues).

Particularly useful contributions help establish:

- Whether a mode actually exposes independent extra buttons;
- Field ranges, units, and timing semantics;
- Differences between transports and firmware versions;
- Whether other consumers correctly interpret the descriptors;
- How to represent currently unknown inputs more clearly.

FreeHid and FreeInput currently share one production input implementation, synchronized through an export workflow rather than maintaining two diverging protocol implementations. Maintenance changes enter FreeInput's input modules first, then are exported through the parent project's `tools/export-hid-translator.ps1`.

## License and attribution

FreeHid-owned code is licensed under [MIT](LICENSE). Preserve the relevant copyright and license notices in copies or substantial portions of the code.

Suggested acknowledgment in your project's credits or third-party component list:

> Uses FreeHid by SHUxBUTTERFLY and FreeInput contributors.  
> https://github.com/butterfly9x9-gif/FreeHid

This acknowledgment does not replace the full license. Third-party code retains its own license and source notices.
