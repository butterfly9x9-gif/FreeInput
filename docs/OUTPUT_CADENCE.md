# Fixed output cadence (local test build)

Input remains source-driven. Every accepted report and every sensor sample is
processed by Core with its original measurement timing. FreeHid's descriptors,
report translation and sample identities are unchanged.

Output uses an independent, monotonic tick grid. `TickTimeline` translates each
source sample time to an output eligibility time at admission. An arriving Switch
report does not make all three results eligible at once. Each result waits for its
own time interval: 125 reports/s with three equally spaced samples selects a
375 Hz grid and, under steady operation, produces three separate output calls.
This applies to mouse, stick, raw IMU and matched virtual IMU results alike.

Only results in the same elapsed tick interval may be combined: relative mouse
increments are summed, absolute axes use their latest state, and sensor history
is retained for the target encoder. Future samples stay queued. Provisional
500 Hz operation uses this same rule, including faster source streams. Input
timestamps and sensor trajectories are not rewritten to match output ticks.

Digital transitions remain ordered complete states. A short press/release inside
one tick is preserved across output opportunities, with the existing synthetic
minimum-hold mechanism. Sensor resets and lifecycle releases are barriers.
Empty ticks do not replay mouse deltas or invent sensor measurements. Late wakeups
skip elapsed slots instead of producing a catch-up burst. Existing stale-motion
budgets remain in force; intentional sample replay time plus one tick is excluded
from queue age. Ordinary receipt jitter does not shift the source timeline; after
a genuine interruption it can re-anchor to receipt timing. Late compatible work
is combined through the current grid boundary, rather than burst-drained. Digital
edges and resets remain separate. A genuine long stall may expire stale relative
motion under the existing safety budget; no claim of lossless stalls is made.

## Automatic selection

- Begin at 500 Hz unless a per-device report period was remembered.
- Measure raw report arrivals or GameInput's provider-timestamped `NativeUpdate`
  stream. The latter estimates effective input updates available to applications,
  not hidden physical USB transactions. Exclude `PolledSnapshot` (including the
  GameInput initial snapshot), UI refreshes and synthetic liveness notifications.
- Require three consistent windows, each at least 250 ms and 32 intervals. Reject
  frequent bursts; tolerate a small fraction of delayed/missing reports. There is
  no deadline that forces an uncertain result into a confirmed frequency.
- Once confirmed, hold the period for this connection. The next connection can
  verify and replace its remembered period. Source report period and sensor sample
  count are separate: a three-sample 200 Hz source selects a 600 Hz grid. This is
  a scheduling frequency, not a claim of 600 distinct USB arrivals. Subject to
  scheduler/backend capacity, each sample occupies its own output tick.
- Multiple physical members select the fastest individual effective cadence;
  their report counts are not added together.
- Persist by physical identity, transport, protocol driver, device version and
  interface. Do not persist anonymous devices or receiver child/slot identities.
  USB and Bluetooth records are intentionally separate. A model name or VID/PID
  alone never identifies a cache entry.
- Sources exposing only polled snapshots cannot prove an input-update cadence;
  they keep the provisional grid rather than reporting the poll rate as hardware.
- Native state-change streams need sufficiently sustained input activity for
  confirmation. Sporadic buttons/idle silence do not force a rate estimate. A
  confirmed effective rate is remembered under the same per-device policy.

The Windows owner writes `device-cadence-v1.txt` under
`%APPDATA%/MapperFrontendV02`. Input, Core and Output worker threads perform no disk
I/O. A missing, invalid or unwritable cache does not prevent mapping.

## Target encoding

Sony and Switch 2 raw IMU output composes all measured rotation increments in the
tick and encodes an equivalent rate over their represented source interval. The
latest acceleration is retained. Matched virtual IMU uses its existing trajectory
integrator; an interval ending at rest must not erase preceding movement.
Switch output retains a time-based history and integrates higher-rate measurements
within each of its protocol-defined 5 ms sample positions when coverage is complete.
No new Input measurements or timestamps are manufactured by this encoding.

## Verification scope

Deterministic tests cover 24 ksample/s into the provisional 500 Hz grid, preserved
relative totals/latest axes/short digital transitions, distinct time slots for
mouse/stick/raw/matched IMU, and Core -> Output steady 125-to-375 Hz replay
(1200 reports, 3600 sample deliveries). They also cover irregular three-sample
gyro plus Flick Stick, long-stall recovery, native effective-update detection,
snapshot rejection, stable and burst arrival estimation,
cache separation/reload and invalid cache entries. Encoder tests cover raw and
matched motion, including direction reversal and a final stationary sample.
Windows timer tests use fake adapters and do not prove game or driver throughput.
The desktop UI shows detection status and the confirmed/remembered grid frequency
under Input Monitor. Pending detection never displays the provisional 500 Hz.
