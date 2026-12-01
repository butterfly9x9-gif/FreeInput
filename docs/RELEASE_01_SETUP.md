# FreeInput 0.1: environment setup and support table

Release preparation dated 2026-12-01. This round is a local installer preview;
no repository upload or public release is requested until the new-PC test.

- Product UI, launcher metadata, host and output helper now use 0.1 (assembly
  numeric form 0.1.0.0). Third-party dependency versions are unchanged.
- The support table has only real-device tested / not real-device tested states.
  Hands-on evidence is not a promise for every firmware/transport. Notes describe
  user actions and connection constraints, not internal investigation history.
- Startup performs a read-only environment inspection. Missing requirements or
  restart/recovery needs lead to Diagnostics, with environment setup first.
  Installation and downloads still require explicit user actions.
- Separate cards cover WebView2, elevation, HidHide, output drivers, output probe
  and crash recovery. The probe checks the Xbox 360 path only.
- The base virtual-output driver is required for virtual-controller output;
  USB/IP is required only by the current Switch 2 composite persona. The packaged
  output helper and SDK supply preparation; HidHide uses its verified installer.
- Shared Evergreen WebView2 is reused. .NET remains bundled. Missing WebView2
  has the launcher's existing download/retry flow before the web UI can open.

Verification: environment dependency policy tests; read-only backend environment
tests; rendered fresh-PC fixtures in Chinese/English and all themes; main UI and
language regressions; installer lifecycle tests with synthetic profiles, including
failed upgrade rollback, repair, active-process exclusion and preserved user data;
release payload integrity/hygiene checks. Hardware/driver setup on the new PC is
still an acceptance test, not a claimed result of synthetic fixtures.

The mapping engine and bridge are unchanged in this round. Staging reuses their
exact integrity-checked pair from the preceding local input/language test build.
Personal profiles, captures, previous UI snapshots and diagnostic evidence remain
outside the distributable payload. No driver or device-hiding change is performed
by the installer itself.
