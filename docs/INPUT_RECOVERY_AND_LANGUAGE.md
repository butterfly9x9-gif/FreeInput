# Input recovery and interface language

## Session readiness and recovery

Discovery alone is not successful initialization. The desktop host separates
`starting`, `waiting` (initialization completed, awaiting valid telemetry), and
`preview` / `running` (valid input snapshot received). Late messages from an old
process cannot update its replacement session.

Automatic input monitoring has a per-source budget of three launches and bounded
backoff. Polling cannot create extra attempts. Explicit Stop pauses recovery;
Reconnect input or selecting a different source resets the budget. Ten seconds
of sustained valid monitoring restores the budget. A live mapping session is
never replaced by automatic monitoring. Waiting for the first input report is
not a reason to restart a process.

Input transport failures preserve their first diagnostic. Switch 2 USB failures
identify unavailable companion interfaces, endpoint/claim failures, factory
calibration reads, setup writes and replies. This does not change the protocol
handshake, install drivers or prove a particular physical device works.

## Support inventory

`frontend/spike/src/product/controllerSupportData.ts` is the public inventory.
Each row describes a model/protocol, transport, implemented features, physical
verification status and limitations. Keep fixture tests distinct from hardware
evidence. Output emulation success does not establish physical input support.
The settings table is collapsed by default and includes unverified entries.

## Language boundary

`i18n.ts` and `locales/en.json` provide system-default, Simplified Chinese and
English display. Windows UI culture is supplied by the host; explicit language
preferences survive restart through the existing workspace checkpoint.

`localize-display.mjs` translates render text and presentation attributes at
build time. It never rewrites option values, identifiers, handlers or mapping
data. Native options must have explicit values. User-owned names use
`translate="no"`, `data-translate="no"` or `verbatim`. Raw diagnostic records stay
unchanged. Visible UI additions must have catalog entries and pass the catalog
coverage test. Language uses the same components and CSS layout in both modes.

## Validation

- `tests/frontend-monitor-recovery.mjs`: bounded failure/retry, manual Stop,
  source change, first-report waiting, mapping isolation and recovery budget.
- `tests/app/switch2_app_tests.cpp`: controlled initialization/read/disconnect
  failures through production Input → Core → Output, plus actionable diagnostics.
- `tests/frontend-localization.mjs`: display translation, catalog coverage,
  explicit option values and preserved configuration/user data.
- `--language-ui-test` in a verification build: translated pages, live enum
  selection, OS/override behavior, collapsed support table, narrow layout, and
  identical navigation icon geometry across languages.
- Existing main UI review, input presentation, layout, conversion, autosave and
  desktop-dialog tests remain regression gates.

Physical Switch 2 Pro testing on the affected computer remains necessary.
This change is a local preview; installer publication and GitHub synchronization
are deliberately deferred until user testing.
