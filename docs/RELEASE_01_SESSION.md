# FreeInput 0.1: session confirmation and status follow-up

Local preview only, 2026-12-01. Keep the public version at 0.1; use the payload
hash to distinguish preview installers. No GitHub sync in this round.

- Environment attention states and untested-controller badges use pale pink
  instead of amber; normal/ready states remain green.
- A running mapping session owns a prominent disabled `Session running` button.
  This uses the actual runtime state, independently of whether the editor draft
  matches the running revision. Preview-only monitoring does not count as mapping.
- Start intent immediately shows `Starting session…` and prevents duplicate clicks
  or automatic-monitor races. The footer remains; changed drafts explain that
  users must stop/restart to apply them.
- Exact saved profile/source revisions reuse compiled configuration. Edited or
  unmatched drafts still compile. An edit/profile change during compilation aborts
  the start intent rather than silently starting a different draft.
- Previously the consent prompt followed compilation, preview stop, HidHide
  inspection, package hashes and plan generation. It now follows only profile
  identity/hash validation. Preview stop and all expensive preparation follow
  consent. Environment, integration and compiled/profile hashes are still checked
  before output; the exact verified compiled bytes become the session snapshot.
- Cancellation leaves the preview/session identity intact and creates no output
  or session snapshot. Host-owned consent is retained; no web-level substitute.

Tests cover cached/edited starts, duplicate requests, edits during compilation,
running-with-dirty-draft state, first-input readiness, all button states and
cancel/conflict behavior against the actual ApplicationService. The host prompt
callback test uses a missing runtime directory and returns Cancel; thus it cannot
start a physical/virtual device or install any driver. Its timing is not a claim
about end-to-end startup latency on every PC.
