# Official HIDMaestro 2.0.3 Windows adapter

The Windows App loads the NativeAOT Bridge. Its application-local managed SDK
uses the HIDMaestro 2.0.3 sources with `preopen-feedback.patch`. The patch
attaches per-controller callbacks before the SDK starts draining its existing
output ring. Each callback closes over the requested slot. The original
creation overloads remain available. This addresses a real Xbox 360 XUSB
request observed before the public create call returned.

Build from the pinned 2.0.3 source ZIP and release DLL in a fresh directory.
The build runs the upstream profile kernel generator and checks all embedded
resources against the original DLL, including their names and byte hashes.
Ship the accompanying upstream license. The build runs no driver installer.

```powershell
$adapter = 'src/platform/windows/output/hidmaestro_official'
& "$adapter/build-local-sdk.ps1" -SourceZip $sourceArchive -OfficialDll $officialDll -BuildDirectory $stage -Dotnet $dotnet
$sdk = Join-Path $stage 'bin/Release/net10.0-windows10.0.26100.0/HIDMaestro.Core.dll'
& $dotnet publish "$adapter/OfficialBridge.csproj" -r win-x64 -c Release "-p:HIDMAESTRO_OFFICIAL_DLL=$sdk" -o $bridgeOutput
```

Use the same app-local DLL when building the managed Bridge regression tests.
The independent consumer continues to use the upstream SDK.

The bridge ABI version is `20009`. The read-only catalog path uses the pinned
SDK's embedded Profile database directly, without constructing `HMContext`.
It lists deployable and placeholder Profiles separately; custom JSON Profiles
can be supplied with `--hidmaestro203-custom-profiles DIR`. To inspect the
selected Profile's descriptor field addresses and high-level SDK writeability:

```powershell
build/v1-win/Release/mapper_pc_app.exe --hidmaestro203-bridge build/v1-bridge/OfficialBridge.dll --list-hidmaestro203-profiles
build/v1-win/Release/mapper_pc_app.exe --hidmaestro203-bridge build/v1-bridge/OfficialBridge.dll --inspect-hidmaestro203-profile dualshock-4-v2
build/v1-win/Release/mapper_pc_app.exe --check-profile <compiled-profile.json>
```

The formal `--serve` path accepts repeatable
`--hidmaestro203-profile [SLOT:]ID`, a user Profile with exact target HID field
selectors, and the normal explicit input authorizations. Virtual output
requires **both** `--authorize-hidmaestro-output` and
`--authorize-hidmaestro203-maintenance`. The latter is deliberately required
on each run: the official SDK currently offers no public create-only switch
that excludes driver install/upgrade or GameInput service maintenance. The App
does not call `HMContext` or `CreateControllerAt` without this authorization.
The bridge never invokes these APIs during catalog inspection or CTest.

`SubmitState` handles controller-like Profile fields exposed by its public
axis/button/hat model; `SubmitMouse`, `SubmitKeyboard`, and `SubmitConsumer`
handle their respective Profile categories. Descriptor fields unsupported by
these public calls are shown as non-writable and rejected before creation.
The pinned `switch-pro` and `switch-pro-usb` Profiles use a 48-byte state
block and a Profile-owned 15 ms input clock. For these Profiles and the
derived source-follow variants,
the adapter submits the complete state block through official
`SubmitRawReport`, with three distinct mapped six-axis measurements selected
near the latest sample at -10/-5/0 ms. The button/hat/stick bytes are checked
byte-for-byte against the pinned SDK encoder. An incomplete or untimeable
trio writes neutral motion while retaining current buttons and sticks;
`HIDMAESTRO203_SWITCH_MOTION` records full-trio updates and these fallbacks.
These count SDK state-block updates, not actual virtual reports: the original
Profiles' clock can overwrite an intermediate update before issuing 0x30. The public
2.0.3 API has no report-clock callback or three-timestamp submit, so exact
per-report sample ownership and physical sampling precision remain unproven.
The high-level SDK cannot independently address repeated identical Usages in
different Collections or Report IDs, so such target bindings are rejected.
Some deployable Profiles therefore have fields that Mapper cannot currently
control. A Profile being listed or deployable is not a claim that every
declared field is writable, nor evidence of actual PnP creation.

The Mapper source-follow variants in `profiles/hidmaestro203-source-follow/`
copy the pinned official Switch Pro Bluetooth and USB Profile definitions,
keeping device identity, descriptor, state layout and protocol replies. Their
active `inputReports` layouts use the official `send: "submit"` rule. The SDK
`ProtocolHost` then builds and writes a report on each state-block submit;
with every layout on submit, it does not start that Profile's 15 ms report
clock. The 15 ms value remains in the JSON but is inactive for these variants.
This is an Output Compatibility choice, not a Core or Input timing policy.
At a 1 kHz source rate, a target needing three distinct measurements spaced
about 5 ms cannot have three *new* physical measurements in every 1 ms report.
The source-follow variant does not reuse an already submitted measurement as
fresh motion: reports without a complete new trio carry neutral IMU bytes
while buttons and sticks continue to update. This is a target-protocol
limitation, not a measured claim of 1 kHz motion fidelity.
The original official Profiles remain available and retain their clock modes.
Other official Profiles with clock-only protocol layouts require separate
protocol-specific validation before changing their delivery policy.

The pinned USB `dualshock-4-v2` also uses a data-only 0x01 report through
`SubmitRawReport`: ordinary controls, two contact IDs and lift flags, six-axis
motion in Sony counts, and a neutral release. The custom
`switch2-pro-controller-composite-source-follow` retains the official USB/IP
identity, descriptor, 24-byte state block, protocol commands and replies;
only its two input-report send rules use `submit`. The dedicated acceptance
entry now selects the official `switch2-pro-controller-composite` clock mode:
its 0x05 motion timestamp is derived from `reportsSent * 4000`, so immediate
~1 ms submits would make that device timestamp advance too quickly. A host still needs to
initialize the composite device and select 0x05 with IMU enabled. This
state block holds one six-axis state, not three independently timed samples.
Offline tests prove layout and capability routing; real USB/IP handshake and
consumer cadence remain unverified. The custom submit variant is retained for
reference and is not the dedicated motion acceptance target.

SDK submission and shared-memory writes are not proof that every report is
read by a Windows HID consumer. The UMDF2 driver can complete one pending
read per state change and keeps a latest-report cache; a consumer's read rate,
driver delivery, and source arrival rate must be observed separately on a real
virtual device. No physical or virtual device is created by offline tests.

No official driver package, certificate, or system trust setting is changed
by building the adapter or running the offline tests. Runtime deployment and
real virtual device behavior require a separate user-authorized test.


### Aim-matched IMU wire precision (ABI 20009)

Core owns the ideal pose. Its six ordered matched fields additionally carry the
unrounded SI values and integration interval. The ordinary held micro-SI values
remain available for direct and legacy mappings. The adapter identifies the
producer by physical source, instance, motion ID, time basis and clock/trajectory
segments. Every output slot has separate state.

For merged source samples the adapter composes their ordered body rotations.
For each component of the resulting rotation log it selects an integer gyro code
nearest to (angle + angular remainder)/(report interval ¡Á radians/sec per count).
The code is limited to the floor and ceiling of the current ideal rate and the
signed 16-bit wire range. The new remainder is angle + old remainder minus the
represented rotation component. At fixed cadence an unsaturated constant rate
has at most half a count times the interval of integrated rounding error.
The adjacent-code constraint bounds kicks when cadence changes. A stopped
report emits zero; a fraction can only be spent during actual movement.
An expiry or trajectory rebase discards the remainder. If a batch ends in a
hard stop, stopping takes precedence over emitting a preceding unreported step.
These per-component bounds do not bound arbitrary downstream camera filters.

The encoder also transports the relative orientation between represented and
ideal poses. For emitted and target body increments S and T it updates
alignment to unit(inverse(S) ¡Á alignment ¡Á T), then transforms endpoint
specific force into the represented body before acceleration quantization.
This preserves the Core trajectory as the sole ideal pose. Quantizer state
is committed after SDK submission. SDK success does not acknowledge a game read.

The Sony clock advances using source integration time rounded to the on-wire
tick. Held submissions have zero new sensor interval. On stop, neutral reports
continue from the accepted sensor clock. Directly switching to the process
clock previously made the penultimate packet appear to wrap. The Nintendo
source-follow report has no comparable per-sample timestamp. One fresh encoded
increment owns the newest slot, with two older slots selected near -5/-10 ms.
A held-only matched submission cannot replay a nonzero trio. Timed history
retains the required duration even at 8 kHz. A reader must distinguish overlapping
history from fresh samples. Consumers using their own scheduling or smoothing
can obtain different integrated angles.

The Windows Core regressions include mixed Mouse/Joystick, legacy 3D, the
48 matched strategy/space/shaping combinations and full-precision metadata.
Run the managed quantizer regression with
`dotnet run --project tests/imu_wire/ImuWireTests.csproj -c Release`.
Append `-- TRACE.csv` for Sony scale, or `-- TRACE.csv switch` for Nintendo.
The independent offline decoder `tests/imu_wire/analyze_readback.py` accepts
the persona and capture directory containing Core trace and framed raw HID reads.
