# FreeHid

Portable C++20 controller-protocol translation by **SHUxBUTTERFLY and FreeInput contributors**.

Repository: https://github.com/butterfly9x9-gif/FreeHid
Parent project: https://github.com/butterfly9x9-gif/FreeInput

把已支持手柄的输入协议翻译成标准 HID Report Descriptor 和二进制 Input Report。
这是独立输入库，不包含 FreeInput 界面、映射引擎、空间算法或 Windows 驱动。
仓库目前为私有；MIT 授权适用于获得副本的使用者。

## Build and test

Requires CMake 3.24+ and a C++20 compiler. No package download or SDL runtime is required.

```sh
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

For embedding, use `add_subdirectory`, disable `FREEINPUT_HID_BUILD_TESTS`,
and link `FreeInput::HidTranslator`. Do not add this and the parent FreeInput
build to one project: they define the same production library targets.
The API is source-level; a stable binary ABI is not promised yet.

## Integration

1. Implement `DeviceTransport` and `PlatformServices` for your platform.
2. Select/register the appropriate `ProtocolDriver` and run `DeviceRuntime`.
3. Consume `StandardHidSink` descriptor/report delivery, or create a
   `StandardHidOutput` from a valid, initialized physical frame and call `encode`.
4. Check errors and recreate the encoder after capability changes. A receiver
   being connected does not mean its controller is initialized.

[The example](examples/standard_hid.cpp) serializes synthetic controls and parses
them back using the production generic HID parser. Lifecycle tests cover transport,
publication ownership and release behavior without accessing hardware.

Raw callback buffers are borrowed only during the callback. Copy them for asynchronous
processing. Preserve source sample timing and disconnection handling; host polling
must not invent sensor samples. Protocol-derived descriptors are marked as such.

## Scope and limits

Source includes drivers for DS4, DualSense/Edge, Switch Pro/Joy-Con, Switch 2,
Xbox transports, selected GameSir/Flydigi enhanced modes, Luna/Stadia and generic HID.
This lists implemented protocol families, **not every firmware/mode hardware-verified**.
See [GameSir/Flydigi scope](docs/CONTROLLER_FAMILIES.md) for those model-specific limits.

Basic buttons, axes and hats can be discovered without knowing their physical labels.
Sensors/touch require a consumer supporting the relevant usage pages and units.
Unknown vendor channels retain raw data; they are not falsely labeled calibrated IMU.
Timestamp provenance and diagnostics may be sideband metadata.

This library does **not** enumerate USB devices, install drivers, hide devices, or
register an OS-visible virtual HID device. Other applications can consume its library
or report stream; software requiring an OS device needs a separate platform bridge.

## License and attribution

FreeInput-owned code is under [MIT](LICENSE). Preserve the copyright and permission
notice in copies or substantial portions. Recommended credit:

> Uses FreeHid by SHUxBUTTERFLY and FreeInput contributors.
> https://github.com/butterfly9x9-gif/FreeHid

That credit does not replace the license. Upstream SDL/zlib, MIT and embedded source
notices retain their original terms: see [protocol notices](third_party/controller_protocols/README.md).
SDL is a protocol/source reference and is not linked or loaded at runtime.

## Maintenance

Production `src/input` and `src/contracts` files are exported unchanged from FreeInput
using `tools/export-hid-translator.ps1` in the parent repository. Fixes should be made
there and re-exported to avoid two implementations diverging. Only public synthetic
tests are included; no player profiles, captures, device identifiers, binaries or old
development history are included.
