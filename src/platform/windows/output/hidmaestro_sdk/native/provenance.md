# HIDMaestro controlled Windows output — offline candidate

PORT_ADAPT source: old read-only repository,
`third_party/HIDMaestro-patched/driver/hmswd/hmswd.c`.
SHA256: `B812F2BDB643118554DB54C87A082C017076FB4648429D400211BC58FFD34679`.
License: adjacent unmodified upstream MIT notice.

Reuses the SDK's native SwDeviceCreate/callback mechanism and ROOT parent. It
does NOT import the old command-line helper, process-global callback variables,
self-log writes, polling fallback that guesses an instance ID, ParentPresent
promotion or reconnect-to-remove command. Each create retains its own handle,
callback context and actual returned identity. A generation property supplied
at creation is rechecked before exact binding validation and exact uninstall.
This generation property is **our provenance marker**. ABI 2 additionally
provides a session-scoped IPC identifier and an immutable runtime profile.
The controlled driver validates both before start; the legacy index/registry
path remains available only for older clients.

`gamepad_backend.cpp` now implements the Windows `GamepadApi` and the formal
App has an explicit `--hidmaestro` output mode. Construction remains inert.
Opening requires an exact finalized v1.8.1 INF/CAT/DLL Driver Store match and
rejects already-present HIDMaestro instances. It creates random session IPC,
then one owned SwDevice (plus the XUSB companion for Xbox 360). Offline tests
use fake device/API edges; no real create, verify, uninstall, or driver update
was executed.

Remaining real-system limits:

* SwDeviceClose is unplug, not uninstall. After closing a known handle this code
  rechecks the exact callback ID/generation before DiUninstallDevice(flags=0).
  No hardware-ID-wide update, index scan, driver/package removal or global sweep.
  Persisted registry state cleanup is not promised by the handle close alone.
  DiUninstallDevice success only confirms top-level removal; child removal has
  not been independently verified. DeviceResult::Ok here is not a complete
  controller-tree cleanup verdict. Full session teardown remains NOT PASS.
* If timeout/failure never supplies a callback ID (including during close),
  complete uninstall cannot be proved. It returns IdentityMissing, never guesses
  an ID from the suffix and never sweeps possible orphan nodes. This is a safety
  limitation, NOT a successful complete teardown path.
* Cleanup failure/reboot-required retains identity for explicit retry. Destructor
  attempts cleanup but cannot communicate a cleanup result; a real session must
  explicitly close and propagate the result before releasing this object.
* A cooperative named mutex prevents a second Mapper session, while random
  session IPC names and device ownership checks prevent accidental reuse.
  It cannot exclude a privileged third-party client that deliberately opens
  the same Windows object; no such driver-enforced writer lease exists.
* The v1.8.1 DLLs were compiled offline but are not a signed, installed
  package. Thus the new backend currently fails closed on this host. A later
  authorized driver deployment and hardware test are needed for real output.

Official API guarantees used:
[SwDeviceCreate](https://learn.microsoft.com/en-us/windows/win32/api/swdevice/nf-swdevice-swdevicecreate),
[SwDeviceClose](https://learn.microsoft.com/en-us/windows/win32/api/swdevice/nf-swdevice-swdeviceclose),
[DiUninstallDevice](https://learn.microsoft.com/en-us/windows/win32/api/newdev/nf-newdev-diuninstalldevice).
