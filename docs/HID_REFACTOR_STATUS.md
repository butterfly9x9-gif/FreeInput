# HID input boundary and timeline refactor

Local integration: 2026-12-04. This records the production boundary, verification
and limits. It is not a hardware compatibility certificate. No installer,
driver changes or repository publication accompany this work.

## Functional boundary

FreeHid's public entry is input/translator.h, linked as FreeHid::Translator.
The host supplies discovery, transport and owner dispatch. query() distinguishes
supported, unsupported and ambiguous interfaces before opening a transport.
open() returns initialization errors explicitly. Each input callback owns a
freehid::Report: **standard Report Descriptor plus Input Report bytes**.

No button labels, layout identities, estimated measurement times or companion
physical frames are required by that contract. Session errors and health counters
are operational diagnostics, not a second functional protocol. The library does
not create a process or an OS-visible virtual device. See the bilingual SDK
READMEs and sdk/examples/translator_session.cpp for a complete integration.

The translator links only portable contracts. The standard parser is a separate
target, FreeInput::StandardHid, also linked only to contracts. Neither target
links the other. Host discovery, native API adaptation and Joy-Con composition
live in mapper_input_portable.

## FreeInput's complete path

1. **Platform discovery and input:** FreeInput enumerates interfaces, associates
   physical devices and receives reports. Identity, receipt time and ordering
   are host observations, independent of HID functional data.
2. **Optional private translation:** known private interfaces use FreeHid. Native
   standard HID uses the OS-parsed descriptor/fields or portable byte parser
   directly; an unknown device is not forced through a private translator.
3. **Standard parsing:** input/hid_report_decoder.h consumes the descriptor and
   reports. The Windows application requires this path for formal sessions;
   missing/mismatched standard descriptions are errors, not private fallbacks.
   Each Joy-Con member is parsed here before host-side pair composition.
4. **Normalization:** contracts/hid_units.h and hid_normalization.h use Usage,
   Collection, logical/physical ranges, units and exponents. Angular velocity
   becomes rad/s, acceleration m/s², and touch coordinates normalized coordinates.
   Split-report touch updates retain untouched state. Array inputs resolve
   selector values through their declared Usage range/list, including nonzero
   logical minima and Null slots.
5. **Sample preparation:** input/sample_timeline.h runs after parsing. Independent
   sensor collections retain independent measurement clocks. Within a report,
   elapsed sample times merge chronologically; unrelated clock origins are
   never directly compared. Single-sample absolute controls join at offset zero.
6. **Mapping:** app/ordered_input.h composes preparation with portable Core.
   Core applies mappings, calibration, spatial algorithms, response curves,
   filtering and composition. Core no longer owns arrival-rate estimation or
   batch reconstruction. Packet-relative deltas enter once; holding an absolute
   value does not manufacture additional button presses.
7. **Output:** the executor schedules prepared samples by delivery offsets;
   adapters encode mouse, keyboard, stick or virtual-IMU output. The application
   no longer installs a global automatic fixed tick. Ordinary single-sample
   reports proceed from actual source arrivals. An optional explicit fixed-grid
   API remains for other embedding/validation uses.

## Timing rules and limits

- Real standard Sensor Timestamp fields are converted using their declared unit,
  unwrapped using the declared range and segmented on clock reset. Null is not
  converted into a fabricated device clock.
- Without measurement times, the consumer estimates a batch timeline from observed
  report arrivals. The first unknown multi-sample batch waits for a subsequent
  arrival to establish an interval. Estimated times are marked ArrivalEstimated;
  FreeHid does not export them as hardware measurements.
- Consumer window inference (`timing/batch_window.h`) observes exact coherent
  sample sequences across reports. Several distinct overlapping windows are
  required before old positions are omitted. Replicated snapshot patterns have
  their own observed update clock. Constant input alone cannot select a model;
  a learned constant-state clock is maintained instead of declaring zero motion.
- A conflicting packet is preserved whole under a new estimated segment. Sustained
  contradictions release the learned model. No VID/PID, controller name or fixed
  125/200/375 Hz table selects the policy. FreeHid reports remain untouched.
- The input monitor distinguishes **received report frequency** from each
  prepared sensor stream's sample frequency. The latter is measured on the
  actual prepared timeline, never report frequency times an advertised batch
  size. Estimated and device-timestamped timelines are labelled separately;
  neither number promises a mouse tester will see the same event frequency.
- Without sample timestamps, freshness is inferred from sustained window structure,
  not proven from a value comparison. Unsupported/ambiguous patterns keep an
  estimated full-batch view. This is not undocumented console-behavior emulation.
- Fast/slow decisions use reconstructed sample advances over the report window.
  A faster stream retains its phase even when successive packets contribute
  different numbers of samples. A slower stream leaves intervening ordinary
  control packets flowing normally; sensor-window suppression never removes the
  whole report. Single retained samples do not inherit the old three-slot delay.
- Output deadlines remain subject to OS scheduling and adapter limits. Batches
  are ordered and paced, with bounded late-wake recovery. This is not a
  hard-real-time guarantee or a claim of zero buffering under contention.

## Layouts and compatibility

tools/mapper-ui-default-layouts.ps1 owns presentation defaults. The translator no
longer emits editor_semantic. Names, shoulder/rear roles and XY stick groups are
FreeInput preferences over standard selectors. Unknown legacy Flydigi receivers
retain numbered channels. An optional Apex 2 layout is selected explicitly;
the application never guesses that receiver's model.

frontend/spike/src/product/controlLayouts.ts accepts prior layout signatures and
migrates renamed IDs only when the underlying source channels match. Labels,
roles, groups and positions are preserved. Legacy Flydigi draft IDs, chord
members, gyro enable controls and composite sticks migrate on the same selected
physical source. A different device still uses the explicit conversion flow.
Reading an old layout does not rewrite stored user data.

The former StandardHidInput sideband structure and legacy CMake alias are removed.
Protocol-internal frames remain implementation details and offline protocol fixtures;
App no longer opens DeviceRuntime or receives these frames from private protocols.
StandardInputSession calls FreeHid's public Session for private interfaces and the
native standard-HID frontend directly for standard devices. Host receipt metadata
is captured independently from the same transport callback. No additional reader
or device discovery loop was introduced.

The independent export computes the translator's source/include dependency closure,
rejecting consumer, timing, layout, native API and platform implementation files.
Its executable integration example compiles without FreeInput's parser or Core.
The standard parser independently links only portable contracts. Architecture checks
also reject a return to App's old protocol-frame fallback.

## Verification

### Descriptor-to-editor regression (2026-12-06)

The previous editor contract fixture listed protocol-internal declarations and
disabled gyro. It therefore missed a production regression: parsing a repeated
standard Variable Input expanded its values into several entries with the same
gyro semantic, causing the editor's unique-selector check to reject the profile.
This was a coverage gap across the public boundary, not a permitted alternate
production ingress.

The descriptor parser now preserves repeated-value-array identity, and
`contracts/hid_value_identity.h` supplies the common occurrence rule used by
normalization and sensor-field listing. A Variable item containing different
Usages is not grouped into a temporal stream. Collections, Report IDs and
independent repeated fields remain distinct. No device name selects this rule.

`tests/input_editor_descriptors.cpp` now uses the same `inspect_input` boundary
as production discovery. The compiler test covers enabled gyro mouse and raw
IMU output for Sony, Switch, each Joy-Con, a composed pair, and an independently
authored two-element standard descriptor with a different Report ID and units.
That generic fixture is not passed through FreeHid.

Timing inference belongs to `src/timing`: report-rate evidence, coherent batch
window inference and prepared-stream rate observation take times/values rather
than device models. `input/sample_timeline.h` is the current gyro/acceleration
adapter into that mechanism. Supporting a future different multi-value Usage
requires an appropriate semantic adapter; Report Count alone is not a licence
to turn arbitrary axes or button slots into time samples. App composes the
prepared stream with Core and read-only telemetry. Telemetry cannot set the
output clock, discard input, or add mapping events. Rate confirmation is reset
when the prepared timeline changes segment.

The report-rate detector accepts a stable observed mixture of transport gaps
after longer agreeing windows. It still rejects frequent bursts and polled
snapshots. This measures the available report stream, not an inferred hidden
hardware sampling rate; sample-time evidence remains separate.

Checks use current production libraries, not copied implementations:

- Portable application regressions: parsing, button edges, mapping curves,
  independent timelines, source-driven delivery, Joy-Con member composition,
  reconnect/capture and architecture dependency rules.
- Isolated FreeHid export: public Session lifecycle/replay, unsupported queries,
  standard descriptor/report ownership and explicit failure handling; no consumer parser.
- Independent FreeInput parser suite: handwritten standard descriptors and Windows
  HidP capability/value-array fixtures, without FreeHid-generated descriptors.
- Handwritten descriptors: units, timestamp wrap/Null, sparse array selectors,
  repeated sensor collections, split-report and direct-root touch.
- Frontend migration, generic controls, input conversion and profile loading.
- Production Profile compiler: 14 existing input families / 263 mappings;
  10 Flydigi/GameSir declarations / 274 mappings; custom XY layout order,
  single-axis targets, Flick, directional and outer-ring mappings.
- Windows CLI, desktop host, TypeScript and production web builds.

This is tested coverage of the functions above, not certification of every
optional item in the entire HID specification. No live controller motion,
driver installation or device-hiding changes were performed for these checks.
Real-device timing and feel still require the local test build and hardware.

Final local results: portable Release **60/60**, Windows Release **70/70**,
isolated FreeHid **5/5** passed. Layout migration, input conversion, profile
loading, custom composite mapping and descriptor naming checks passed. All
12 Sony-to-virtual-controller raw-IMU configuration checks and touch/FlickStick
configuration checks passed against the freshly built output bridge. The runtime
integrity check passed for 783 files / 256 trusted components; the complete
Windows PowerShell service entry passed its health check without opening devices.

## Local evidence and builds

Generated results stay out of source documents and user profiles:

- build/input-boundary-portable-20261203/: portable checks and logs.
- build/input-boundary-windows-20261203/: Windows integration checks and logs.
- build/hid-refactor-final-20261204/: fresh local runtime build.
- External freehid-boundary-final-20261204/: isolated exported FreeHid consumer.

Existing AppData profiles, layouts, recordings and installed application are not
rewritten by building or running these offline checks.

Local test entry: build/hid-refactor-final-20261204/runtime/FreeInput.exe.
Exit an older running instance before opening this entry. Keep its runtime
directory together; the executable alone is not a standalone distribution.

## Follow-up: raw layouts and preview (2026-12-04)

Known devices can select **Raw HID layout**: independent axes, numbered buttons
and hat directions. This is a FreeInput presentation preset, not FreeHid metadata.
Existing mapping identities remain stable; independent axes can be regrouped and
compiled through the same descriptor selectors. Default layouts remain selectable.

The preview previously consumed legacy sensor batches, which are empty after the
standard descriptor boundary. `src/app/standard_motion_preview.h` now projects the
common normalized/timed HID sensor readings for the UI attitude consumer only.
It does not put private sensor data back into FreeHid reports or mapping input.
The preview uses the first complete sensor pair; mapping selectors stay independent.

The reported live gyro-clutch failure and backward FlickStick full turn were later
traced by the user to simultaneous Steam mapping; they were not attributed to these
changes. Offline DSE descriptor/report replay of the saved
session profile suppresses gyro mouse while L1 is held and produces approximately
one quarter/half of its configured 6555-count turn for right/back flicks. Raising
the configured 2D deadzone suppresses the replay; doubling sensitivity doubles
output. Alternating-motion replay changes with the configured filter enabled.
These checks establish execution of the offline path, not correct in-game behavior.

Session summaries now include bounded aggregate motion diagnostics: clutch field
availability/held/blocked counts, filtered/shaped sample counts, suppressed gyro
mouse counts and FlickStick counts. They perform no per-frame file I/O and never
change output decisions. Counts describe Core processing, not game receipt.

Follow-up verification: Windows Release 70/70; TypeScript, production web build,
raw layout migration, generic rendering and localization passed. The runtime
integrity check passed for 783 files / 256 trusted components. No physical motion
or in-game result is claimed. Local test runtime:
`build/hid-motion-followup-20261204/runtime/FreeInput.exe`.

## Timeline policy correction (2026-12-04)

The previous completion statement was too broad: it reconstructed time by dividing
report intervals by declared sample counts, but did not classify repeated windows.
This follow-up adds consumer-side inference and integration regression tests.

Local recorded evidence (kept outside source): the Xunlong 2 capture reconstructs
approximately 126.2 samples/s; the supplied ~1000-report/s capture reconstructs
approximately 200.0 samples/s. Neither number is a runtime constant. Tests also
cover genuinely fresh batches, 2/4/7-position windows, constant values, replicated
snapshots, pattern changes, device timestamps, relative controls, slower sensor
streams and faster streams that contribute alternating one/two new samples.

These are offline replay and regression results. Mouse-event frequency in a game
or a browser test is not identical to the reconstructed sample clock and still
requires the new local runtime to be tested on hardware.

The inferred clock uses bounded phase correction against arrivals so changing
period estimates cannot accumulate unbounded scheduling delay. An alternating
one/two-position 200Hz stream over 125Hz reports passed a 40-second virtual-time
deadline check. Output recovery now records the actual queue handoff time rather
than the earlier readiness check; a deterministic preemption regression verifies
that a delayed handoff cannot cause the next sample to burst immediately.

Final Windows Release suite: 70/70 passed; the additional deterministic handoff
regression passed afterwards. Recorded evidence through the standard-HID sample
preparation path: Xunlong 2 reconstructed clock 126.223Hz; supplied 1000Hz capture
200.005Hz. Raw packet-relative input was retained once per report in both replays.
Runtime script/adapter health and integrity checks passed (783 files, 256 trusted
components). New isolated local test entry:
`build/hid-window-timeline-20261204/runtime/FreeInput.exe`.
No installer was generated and no GitHub update was made in this follow-up.

## Periodic Switch interruption investigation (2026-12-04)

The live diagnostic session showed approximately five-second periodic gaps of
165–170ms in usable sensor input. Output accepted/delivered counts matched, with
no motion expiry or output backpressure. Raw read callbacks also include command
acknowledgements, so their maximum interval alone did not reveal the input gap.

A raw-wire A/B capture, with the desktop app closed, separated passive HID
enumeration (`--list`) from full logical discovery (`--list-devices`, including
GameInput discovery). Two passive passes caused no initialization replies. Both
full passes produced USB handshake/report-mode/IMU-enable/SPI-calibration replies
and approximately 140ms gaps in 0x30 input. The app had repeated full discovery
every five seconds. These interruptions occur before HID translation and sample
reconstruction; a timeline cannot recover sensor data the device did not send.

`frontend/host/DeviceInventoryCache.cs` now owns discovery metadata, invalidated
by a passive Windows present-device topology snapshot. Device polling, profile
compilation and session preparation reuse that catalog. Live input is never
cached here. Plug/unplug invalidates the catalog; a topology change during an
enumeration is not cached. Standalone adapter use still supports direct discovery.
Initial discovery and topology changes can still invoke the native provider;
this fix removes periodic probing of an unchanged device set, not every possible
interruption caused by external programs or a hardware topology change.

The same cache exercised on the attached third-party Switch device over five
polls performed one full discovery. The following approximately 22 seconds had
no repeated initialization replies; maximum 0x30 inter-report gap was 24.2542ms.
Raw captures remain in the external local evidence directory, not source or the
runtime package (173248 passive/full A/B; 174712 cached-discovery verification).

A second defect was real: small phase corrections let an inferred sample clock
remain hundreds of milliseconds behind receipt time after repeated interruptions.
Consumer reconstruction now starts a fresh segment when phase error exceeds its
jitter allowance. It does not integrate unknown missing motion or alter measured
device timestamps. The allowance includes a 32ms floor so normal host jitter does
not continually reset high-rate streams. A regression first reproduced the old
lag, then verified repeated 170ms interruption recovery, coherent paired sensors,
monotonic recovery and normal 8kHz receipt-jitter tolerance. Existing independent,
rolling, replicated, slower/faster and device-clock fixtures remain applicable.

Local test runtime: `build/hid-stall-fix-20261204/runtime/FreeInput.exe`.
This diagnostic runtime retains the bounded quaternion trace writer for the next
mapping test. Raw capture validation is not a claim of verified in-game feel.

## Standard HID conformance scope

See [HID_CONFORMANCE.md](HID_CONFORMANCE.md) for the tested expressions,
Windows/portable coverage, explicit bounds and verification commands. The current
closure removes the private shortcut; it is not a certification of every possible
HID Usage or every physical controller/firmware.

## Boundary closure verification — 2026-12-04

All three closure items are implemented: the App-only standard ingress replaces
its internal protocol-frame shortcut; FreeHid exports only its translation
source/include closure; independent standard-descriptor and Windows HidP tests
cover the parser changes. The old sideband report structure is deleted.

- Release application build: passed.
- Full configured regression suite: **75/75 passed** (including native HID,
  Switch/Joy-Con, Sony, Xbox/native API, output timing and dependency checks).
- Separate FreeHid export/configure/Release build: passed.
- Exported public Session test: **1/1 passed**, without FreeInput parser/Core.
- Export manifest: **61/61 hashes matched**; build artifacts remain outside export.
- Architecture check: 221 native files, 377 include edges; independent translator
  closure of 49 translation/contract files; no prohibited dependencies or cycles.
- Source hygiene: passed, 777 inspected source/document/tool files.

The Windows value-array checks use a deterministic API fixture, not a physical
device. Existing controller replay tests are distinct from hardware validation.
This closure changes the sources and local native build; it does not update an
installed app, publish repositories or replace the previous installer. The earlier
runtime paths above document prior experiments, not a packaged copy of this closure.

## Follow-up audit — closure qualification (2026-12-04)

The previous 75/75 regression result remains valid for that suite, but its broad
closure conclusion was too strong. Inspection of paths outside the real-time
Orchestrator found two remaining gaps:

1. Device-list publication in `app/windows_main.cpp` still constructs private
   protocol devices and reads `declared_hid_description()` / `capabilities()`.
   Session preflight in `app/validation.cpp` does the same for field availability.
   The real-time input boundary is bytes-only, but these surrounding product
   paths still depend on private translator implementation declarations. They
   need a common standard-descriptor capability snapshot rather than private
   protocol object access.
2. Touch preflight accepts X/Y only beneath a Digitizers Finger collection
   (0x0D:0x22). The generic parser and normalizer already accept direct-root
   Touch Pad coordinates. An offline probe against the production Release
   libraries reproduced this discrepancy: both representations decoded one
   active contact at X=.25, Y=.75; the direct-root left-region mapping returned
   Invalid / `touch_region_not_declared`, while the equivalent Finger form
   opened successfully. This is a downstream consumer restriction, not a
   limitation of the tested descriptor decoding or a device-specific issue.

The follow-up reran six standard/boundary checks and the isolated FreeHid public
Session check, all passing. The new negative-path probe is under the local
`build/hid-boundary-audit` directory and is not part of released sources. No
production code, installed app, driver or device visibility changed in this
review. These two gaps must be closed and covered end-to-end before describing
all FreeInput product paths as fully conforming to the agreed boundary.

Confirmed portions: FreeHid's functional Report has only descriptor/bytes;
independent export builds without consumer libraries; native HID bypasses the
translator Session; layout names/groups remain FreeInput preferences; timeline
inference is consumer-owned and does not dispatch by VID/PID/controller name.

## Follow-up implementation — remaining product paths (2026-12-04)

This section supersedes the two open findings in the follow-up audit above.

1. Static device listing and mapping preflight now use the host-owned
   `input/input_description` snapshot. Private protocols provide standard bytes
   via public `freehid::describe_input`; native HID descriptions bypass FreeHid.
   App no longer constructs private protocol devices to read functional input
   declarations. Dynamic descriptions remain deferred until initialization.
2. `app/profile_input_validation.h` is shared by preflight and initialized-input
   checks. Root single-contact pads/screens and child Fingers follow the same
   standard contact grouping. Fields belonging to different contacts cannot be
   combined to pass a mapping requirement.
3. The live gate now validates actual HID field references, including clutch,
   layers, chord members and paired stick axes. Previously a deferred descriptor
   could pass only numeric capability-count checks. Descriptor results are cached
   per source and invalidated when the description or profile changes. Paired
   logical sources use their own source identity; hot profile replacement is
   checked against observed descriptors before changing the running plan.
   Disabled mappings no longer add capability-count requirements.
4. StandardInputSession can reopen after close/failure. Close retains diagnostic
   counters; the next open resets decoder, clocks, descriptor and counters.
5. The architecture firewall covers device listing/preflight as well as the live
   Orchestrator, and standalone export excludes the new host-only module.

FreeHid's functional output remains exactly descriptor/report bytes. Default
layout names and grouping remain FreeInput-owned. Timeline reconstruction remains
consumer-owned; this follow-up adds no vendor-specific timing branch or device
refresh operation. Device transport/lifecycle and feedback-control availability
are operational interfaces, not functional input companions.

These changes are source/local native build changes. They do not replace an
installed application, publish repositories or regenerate an installer.

Verification of this follow-up:

- Release native build succeeded; full CTest **76/76** passed.
- Independent FreeHid export: **61/61** manifest hashes matched; a separate
  build from that export and public integration test **1/1** passed.
- Architecture firewall: **224** native files, **386** include edges passed;
  standalone translator closure remains **49** translator/contracts files.
- Source hygiene: **781** inspected source/document/tool files passed.
- This is deterministic replay/API-fixture verification, not new hardware
  certification. Standard descriptor coverage and explicit bounds remain listed
  in `HID_CONFORMANCE.md`; no universal-device certification is claimed.
