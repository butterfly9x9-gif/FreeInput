# Standard HID boundary verification

This document describes tested behavior, not certification of every HID Usage,
firmware, operating system or possible descriptor. The consumer does not depend
on FreeHid-generated descriptors or vendor/model identifiers.

## Production boundaries

- `FreeHid::Translator`: private wire reports → standard Report Descriptor and
  Input Report bytes. `freehid::Report` has exactly those two members. Host
  arrival time, identity, physical layout and reconstructed sample times are
  not output companions. Device-provided measurement times can be encoded as
  standard Sensor Timestamp fields; estimated times cannot.
- `StandardInputSession` in FreeInput: native HID goes directly through the OS
  field frontend or byte parser. Private input uses the public FreeHid Session.
  Native non-HID game-input APIs are adapted by the host before this boundary.
  All functional data is decoded/normalized from a standard HID description.
- `FreeInput::StandardHid`: independently linkable parser/normalizer. It has no
  translator, mapping, layout, platform or timeline library dependency.
- Sample reconstruction, layout defaults, device association and output delivery
  remain consumer responsibilities. Internal protocol frames are implementation
  details, not a second FreeHid output interface.

## Coverage matrix

| Standard expression | Verification |
| --- | --- |
| Logical ranges, signed/unsigned values, unaligned fields | `hid_conformance`; signed widths 2–64 and unsigned platform maximum |
| Usage lists and ranges in declaration order, extended Usage Pages, nonzero array minima | `hid_conformance` |
| Delimiter aliases | Portable parser accepts preferred usage; Windows chooses HidP preferred capabilities |
| Constant/padding fields, including widths over 64 bits | `hid_conformance` |
| Report IDs, Push/Pop, separate Input/Output/Feature offsets | `hid_conformance` |
| Retention across reports and Null values | `hid_conformance`, `hid_report_decoder`, application suites |
| Units/exponents/physical ranges and omitted Physical Min | `hid_units`, `hid_conformance` |
| Angular velocity and acceleration normalization | Independent descriptors plus protocol replays |
| Repeated sensor samples and collection identity | Independent portable descriptors and `windows_hid_description` |
| Standard Sensor Timestamp, range wrap, Null/reset behavior | `hid_report_decoder`, application validation |
| Direct-root and Finger-collection touch, split-report updates | `hid_report_decoder`, application validation, Sony replays |
| Contact Count is metadata, not another contact | Sony/SDL family application regression |
| Windows HidP unsigned maxima and preferred aliases | `windows_hid_description` |
| Windows value arrays, unaligned samples and signed extraction | `windows_hid_description`; three 12-bit samples extracted by the production path |
| Native HID with no translator | Generic HID application tests and Windows offline capability fixture |
| Bytes-only translator lifecycle, unknown input, failures and ownership | Standalone `translator_public_session` |

The Windows test injects the two HidP extraction functions at the platform API
boundary. It exercises the real conversion, array expansion, value extraction,
generic input and normalization code without opening a device or installing a
driver. It does not pretend to be a hardware/Windows-kernel integration test.

## Explicit implementation limits

The portable parser currently bounds descriptions to 4096 fields/controls and
scalar extraction to 64 bits. Larger constant padding is skipped safely. HID
logical/physical Main-item ranges retain the values declared by the descriptor;
unknown usages remain described fields, not invented controller meanings.

Windows uses the official HidP capability/value APIs. Scalar extraction through
HidP_GetData is up to 32 bits; repeated value arrays use HidP_GetUsageValueArray
and the common field representation up to 64 bits. Unsupported sizes fail
explicitly rather than truncate. This platform limit is distinct from the
portable raw-descriptor parser's wider extraction support.

Only the preferred usage of a delimiter alias group is exposed as a control.
Alternate names do not create duplicate controls. A touch surface's logical X/Y
extent is normalized; a circular physical outline is not inferred from those
coordinates. The consumer does not invent time, physical shape or button names
when these are not specified.

No-time multi-sample reconstruction remains a separate estimated timeline. A
successful parse alone does not prove a physical sample is new, or a particular
hardware/output report frequency.

## Reproduce

Application build (Windows prerequisites in BUILDING.md):

```powershell
cmake --build build/hid-refactor-final-20261204/windows --config Release
ctest --test-dir build/hid-refactor-final-20261204/windows -C Release --output-on-failure
python tools/check-architecture.py
pwsh -File tools/check-source-hygiene.ps1
```

Independent translator:

```powershell
pwsh -File tools/export-hid-translator.ps1 -Destination <new-directory-outside-source>
cmake -S <export> -B <separate-build-directory>
cmake --build <separate-build-directory> --config Release
ctest --test-dir <separate-build-directory> -C Release --output-on-failure
```

The export follows `src/input/freehid.cmake` and its quoted include closure.
It rejects consumer/platform modules instead of recursively copying `src/input`.
Its source manifest hashes every exported file. It includes no user profiles,
logs, build outputs, device evidence or historical UI snapshots.

## Standards consulted

- [USB HID 1.11](https://www.usb.org/sites/default/files/documents/hid1_11.pdf):
  local usage ordering, extended usages, delimiters, globals and padding.
- [Microsoft value capability arrays](https://learn.microsoft.com/en-us/windows-hardware/drivers/hid/value-capability-arrays):
  repeated value arrays and the limitation of first-item scalar extraction.
- [HidP_GetUsageValueArray](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/hidpi/nf-hidpi-hidp_getusagevaluearray):
  packed, little-endian unaligned array extraction.
- [Button capability arrays](https://learn.microsoft.com/en-us/windows-hardware/drivers/hid/button-capability-arrays)
  and [link collections](https://learn.microsoft.com/en-us/windows-hardware/drivers/hid/link-collections): preferred alias ordering.

## Product-boundary regression (2026-12-04 follow-up)

`contract_app_hid_boundary_tests` extends descriptor checks through discovery,
preflight, the live input gate, Core and the fake output sink:

- Equivalent direct-root Touch Pad and Finger declarations each produce exactly
  one mapped keyboard press/release. Neither uses a private translator.
- Contact state and required coordinates must belong to the same contact;
  coordinates on another Finger cannot satisfy the mapping declaration.
- Public pre-open DSE descriptor bytes equal the descriptor from replayed input;
  descriptor discovery performs no transport open/read. Capabilities are derived
  by the consumer parser, not copied from private protocol objects.
- Missing clutch, chord member, layer and second-stick-axis HID references are
  rejected. The initialized descriptor is checked even when unavailable during
  preflight; profile replacement invalidates that validation cache.
- A host input session can close, reopen with a different standard descriptor,
  and retry an unsuccessful open, without retaining prior clocks/counters.

Architecture checks also cover App listing/preflight, not only Orchestrator.
The independent export rejects the new host-only input-description module.
