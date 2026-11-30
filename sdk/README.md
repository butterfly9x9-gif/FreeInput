# FreeInput portable components

By SHUxBUTTERFLY and FreeInput contributors.
Source: https://github.com/butterfly9x9-gif/FreeInput (currently private).

These components build without FreeInput's UI, mapping engine, Windows backend,
SDL runtime, HidHide or HIDMaestro. They use the same files as the application.
The C++ API is currently source-compatible only; no stable binary ABI is promised.

```sh
cmake -S sdk -B build/sdk
cmake --build build/sdk --config Release
ctest --test-dir build/sdk -C Release --output-on-failure
```

For spatial aiming only, add `-DFREEINPUT_BUILD_HID=OFF`. Consumers link
`FreeInput::SpatialAim` or `FreeInput::HidTranslator` from this CMake project.
Do not add the SDK and application CMake roots to the same parent project:
the application already defines the translator target.

## Spatial aiming

See [the equations and reuse guide](../docs/SPATIAL_AIM.md).
The header-only projector requires the pre-sample orientation and measured
body rotation increment in radians. It does not include sensor fusion,
deadzone, acceleration, filtering, bias calibration or output delivery.

## HID translation

The `src/input` library consumes transport input and produces a physical frame.
`StandardHidOutput::create(first_frame)` fixes the descriptor for a session;
`encode(frame, report, error)` produces standard HID Input Report bytes.
Check both return values, do not use a failed report, and recreate the encoder
after a capability/descriptor change. A not-yet-initialized controller is not a
valid first frame. A descriptor produced by translation is explicitly marked as
protocol-derived, not falsely attributed to the physical controller.

To use a real controller, implement `DeviceTransport` and `PlatformServices`,
select/register the required `ProtocolDriver` implementations, and run
`DeviceRuntime`. Its transport callbacks own raw buffers only during the callback;
copy data if processing asynchronously. Honor initialization, disconnection,
bounded waits, allowed output requests and source timing. Do not turn host polling
into fictitious sensor samples. Platform USB/HID I/O intentionally remains outside
the portable translator.

Basic controls can be discovered through the standard descriptor without model
names. Sensors/touch also require the consumer to support the relevant HID usage
pages and units. Timestamp provenance and diagnostic companions in `StandardHidInput`
are sideband information, not invented standard HID fields. A consumer accepting
only OS-enumerated devices needs a separate virtual-HID bridge; this library does
not register a Windows device by itself.

The example roundtrips synthetic controls through the production serializer and
parser without accessing hardware. Product protocol tests remain in the main
repository. This does not claim all firmware/connection modes are hardware-verified.

## Distribution

For the HID translator alone, use `tools/export-hid-translator.ps1 -Destination
<new-empty-directory>`. The resulting **FreeHid** repository has a root CMake
project, MIT license, upstream notices, an example and offline lifecycle tests.
Repository: https://github.com/butterfly9x9-gif/FreeHid (currently private).
This export excludes the mapping engine, spatial algorithms and platform backends.

`tools/export-portable-sdk.ps1 -Destination <new-empty-directory>` exports the
production source and these examples into a standalone tree, preserving paths.
`-SpatialOnly` exports the seven spatial headers (three algorithm entries,
shared projection/math/types and the compatibility dispatcher), guide, license
and example. Each algorithm has its own directly includable header:
`gravity_ray_aim.h`, `axis_space_aim.h`, `axis_ray_aim.h`.
Every exported source file is hashed in `SOURCE-MANIFEST.json`.

Retain [FreeInput's MIT license](../LICENSE) and applicable notices in
`third_party/controller_protocols`. Protocol implementations retain their existing
source notices; FreeInput's license does not override SDL/zlib or other authors'
terms. The spatial-only export does not include the HID protocol implementations.
