# FreeInput portable components

By SHUxBUTTERFLY and FreeInput contributors.
Source: https://github.com/butterfly9x9-gif/FreeInput.

These components build without FreeInput's UI, mapping engine, Windows backend,
SDL runtime, HidHide or HIDMaestro. They use the same files as the application.
The C++ API is currently source-compatible only; no stable binary ABI is promised.

```sh
cmake -S sdk -B build/sdk
cmake --build build/sdk --config Release
ctest --test-dir build/sdk -C Release --output-on-failure
```

For spatial aiming only, add `-DFREEINPUT_BUILD_HID=OFF`. Consumers link
`FreeInput::SpatialAim`, `FreeHid::Translator`, or the independent
`FreeInput::StandardHid` parser from this CMake project.
Do not add the SDK and application CMake roots to the same parent project:
the application already defines the translator target.

## Spatial aiming

See [the equations and reuse guide](../docs/SPATIAL_AIM.md).
The header-only projector requires the pre-sample orientation and measured
body rotation increment in radians. It does not include sensor fusion,
deadzone, acceleration, filtering, bias calibration or output delivery.

## HID translation

The public entry point is `input/translator.h`; link `FreeHid::Translator`.
The host enumerates devices and provides `DeviceTransport` and `PlatformServices`.
Create a `freehid::Session`, call `query(candidate)`, and open a supported device
with a report callback. Every callback receives only an owning standard HID
Report Descriptor and Input Report byte vector. No FreeInput layout, mapping
configuration, private sample metadata or UI is required to interpret them.

`Unsupported` leaves the transport unopened. It means no private translator
matches; the host can still use its ordinary standard-HID path. `Ambiguous`,
initialization failures, malformed input and disconnection have distinct results
or health counters. Do not confuse successful opening with receipt of live input.

Transport/services must outlive the session. Callbacks run on the owner/source
context; queue owner work and invoke `process_input()` from the host dispatcher.
Do not close or pump recursively from a callback. Stop queued work, call `close()`,
then release the session and transport. The library creates neither a background
service nor an operating-system virtual HID device.

Device measurement timestamps, when actually available, are encoded as standard
Sensor Timestamp fields with explicit units. Missing timestamps are HID Null;
arrival estimates are not advertised as device measurements. Arrival time and
physical device identity belong to the receiving host, outside the functional
HID descriptor/report contract.

See `sdk/examples/translator_session.cpp` for a complete public-API replay using
an in-memory Luna transport, including unsupported input and failure handling.
It is an offline integration test, not a claim of a hardware test. The independent
handwritten-descriptor test additionally verifies standard units and timestamps
without relying on the translator's descriptor generator.

## Distribution

For the HID translator alone, use `tools/export-hid-translator.ps1 -Destination
<new-empty-directory>`. The resulting **FreeHid** repository has a root CMake
project, MIT license, upstream notices, an example and offline lifecycle tests.
Repository: https://github.com/butterfly9x9-gif/FreeHid.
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
