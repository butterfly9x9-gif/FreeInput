# Filter design history: old and current

[中文](FILTER_DESIGN_HISTORY.zh-CN.md) · Recorded: 2026-12-05

This records the locally regression-tested development implementation. This
GitHub update publishes documentation only; the program changes and an installer
are not released with it. Reference paths describe the development source tree.

## Scope and decision

This record preserves the reasoning, equations and feedback behind FreeInput's
filter design. **Old** means the early design reconstructed and clarified during
the comparison work. **Current** means the implementation retained for players.
Neither name refers to a Profile schema or preset-table revision.

The early document was not a complete executable specification. Its reconstruction
required decisions about branching, periodic evidence and peak thresholds. This
record describes the final reproducible reconstruction, not a claim that every
detail was present in the original draft.

The UI now offers only **Off / On** for WDP and PEAKSTOP independently, with
strength sliders and advanced controls. The old implementation is retained in
an isolated test reference; it is **not compiled into the production application**.

## Common intent

The input `x` is a two-dimensional aim-rate vector after HID normalization,
sample-timeline preparation and spatial projection. `dt` belongs to that motion
sample. Filtering does not translate device protocols or change report rates.

Both WDP designs use `C = (1-W)(1-D)P`:

- W measures movement amplitude relative to a reference speed.
- D measures directional coherence.
- P supplies evidence of back-and-forth movement.

Confidence is a suppression heuristic, not proof of player intent. A smoothed
estimate B gives the residual `R = x-B`. Residuals can contain intentional fine
adjustments as well as tremor. PEAKSTOP separately addresses small movements
following deceleration from faster motion.

## WDP comparison

| Element | Old | Current | Reason for the distinction |
| --- | --- | --- | --- |
| Observation | N motion samples | Duration windows | The current window represents a consistent time scale across sample rates |
| W | Sample RMS / reference | Duration-weighted RMS / reference | Unequal sample durations receive appropriate weights |
| D | Mean unit-direction length | Net angular displacement / total angular travel | Tiny opposing noise does not count as much as strong sustained travel |
| P | Regularity of reversal intervals | Geometrically confirmed reversal events | Repeated movement need not be strictly periodic; isolated sign flips need confirmation |
| B | Fixed coefficient per sample | Time-constant EMA using dt | Follow speed is expressed in time |
| Whole/residual path | Hard D threshold | Smooth correction blend driven by D | Avoid a single threshold switching the entire action |
| Strength entry | Continuous-confidence timer, reset on jumps or branch changes | Separate path strengths; gradual rise and immediate fall | Avoid resetting a shared timer whenever the selected branch changes |

### Amplitude and direction

Old: `RMS = sqrt(sum(|x_i|²)/n)`.

Current: `RMS = sqrt(sum(|x_i|² dt_i)/sum(dt_i))`, using only the portion of each
sample inside the window. Both use `W = clamp(RMS/V,0,1)`. An optional current
raw-path peak protection takes the greater of the RMS evidence and normalized
window-peak evidence when enabled.

Old: `D = |sum(unit(x_i))/n|`; zero vectors contribute zero direction.

Current: `D = |sum(x_i dt_i)|/sum(|x_i|dt_i)`; a stationary window uses 1.
In plain terms, this compares net progress with total distance travelled.

### Reversal evidence

The final old implementation measures gaps between opposite nonzero samples.
At least three reversals are required to obtain two intervals:

`P = mean(gaps)/(mean(gaps)+stddev(gaps))`.

Fewer events yield zero. One interval cannot establish regularity. The initial
reconstruction also multiplied by reversal density `K/(n-1)`. That diluted
evidence when sampling the same movement more densely, so it was removed.

The current implementation accumulates opposite angular travel and requires
minimum duration and angle before confirming an event. Its weight `w_j`
represents opposition coherence and can be refined by continued travel without
counting another event. Inside the event-memory window:

`P = clamp((sum(w_j)-1)/2,0,1)`.

This is evidence of confirmed reversals, not the old regularity metric.

### Base, residual and output

Old: `B_i = B_(i-1) + λ(x_i-B_(i-1))`.

Current: `B_i = B_(i-1) + (1-exp(-dt/τ_B))(x_i-B_(i-1))`.

Both initialize B to the first input and analyze raw and residual motion
separately. The old path selection uses raw D:

- Below D0: `y_candidate = (1-s)x`, using raw confidence.
- At or above D0: `y_candidate = B+(1-s)R`, using residual confidence.

A branch change or confidence jump greater than δ resets continuous time T;
otherwise T accumulates dt. `s = min(s_max,C(1-exp(-T/τ_enter)))`.
Switching and resetting do not guarantee output continuity at the boundary.

The current design maintains separate strengths `s_x` and `s_R`. When evidence
C is at or below the previous strength, strength follows it immediately;
otherwise it approaches C exponentially using the entry time constant, then
applies the strength cap.

`u = clamp((D_x-D_low)/(D_high-D_low),0,1)`, `m = u²(3-2u)`.

`y_candidate = x-(1-m)s_x x-m s_R R`.

At m=0 it corrects the whole input; at m=1 it corrects only the residual; between
them it blends corrections. The transition bounds remain tunable. This does
not promise to preserve B completely at every m.

## PEAKSTOP and parameter ownership

The old reconstruction reduced controls by removing historical-speed lookback
and its dedicated attenuation cap, and sharing N with WDP:

`p_i = max(|x_i|,p_(i-1)exp(-1/N))`.

It compares current speed with the remembered peak, retaining minimum peak,
non-increasing speed, direction and confirmation gates. After N samples an
unrefreshed peak still retains about 36.8%; N is not a hard expiry.

Initially the minimum peak shared WDP's amplitude reference. They were split
because increasing the WDP reference encourages suppression, while increasing
the minimum peak makes PEAKSTOP harder to trigger. Sharing them opposed the
intended direction of the strength control.

Current: `p_i = max(|x_i|,p_(i-1)exp(-dt/τ_peak))`.

With current speed v, historical speed v_past at the braking lookback and
smoothstep S:

`request = stop_max · S(V,2V,p) · (1-S(0.15,0.45,v/p)) · S(0.15,0.50,clamp((v_past-v)/p,0,1))`.

Sufficient history, non-increasing speed and direction cosine at least 0.3 are
required. A positive request must persist for the confirmation duration; a zero
request resets it. Confirmation does not buffer input for later delivery.

Peak memory answers how fast movement was; lookback measures recent slowing;
the independent cap bounds this assistance. These add controls but represent
different evidence. Sustained slow travel after fast travel can still be
affected temporarily; this is not infallible intention recognition.

## Composition and linked presets

In combination, the WDP candidate is multiplied by `(1-stop_strength)`, followed
by one shared constraint: bounded correction relative to raw input, no amplitude
amplification and exactly zero output for zero input.

The current slider uses linked parameters only. Today's 60 corresponds to the
former preset maximum. From 60 to 100, all visible module parameters and the
shared correction cap continue moving. Maximum strength does not mean every
parameter reaches its allowed maximum: the PEAKSTOP cap extends only from 0.8
to 0.82 while other controls change too, limiting unnecessary stop/release jumps.
Zero is the weakest preset; Off is the actual bypass.

## Why retire the old player option?

User testing first reported excessive jitter with the reconstruction at high
strength. Correcting P and the related settings improved suppression, but fine
adjustments felt sticky or interrupted. Lower strength helped; the user still
preferred the current filter overall and requested removal of the old option.

Hard switching, entry resets, long sample memory and base lag are plausible
contributors, but have not been isolated by controlled hardware experiments.
The observed feedback and these possible explanations are deliberately separate.
This is a product decision, not proof of universal superiority across all devices.

## Migration and isolation

- Current and disabled modules retain their selections and values.
- Opening an old-algorithm draft restores its saved current parameters, rather
  than treating its old slider percentage as an equivalent new preset.
- Archived old values and the shared correction cap are retained. A notice is
  shown until the next filter edit. Normal save/compile persists the selection.
- Direct native configurations requesting the retired algorithm are rejected
  explicitly. They must be migrated through the UI, not silently reinterpreted.
- The old snapshot lives in `tests/reference/retired_filter`, in a separate
  namespace, included only by a test executable. Production Core has no old
  engine, sample queues or algorithm dispatch. Serialized legacy fields remain
  readable for compatibility but cannot activate the retired algorithm.

Current math lives in `src/core/gyro/filter`: `analysis.h`, `statistics.h`,
`reversals.h`, `peak_stop.h` and `engine.h`. UI migration is in
`frontend/spike/src/product/filterModel.ts`; presentation in `FilterTuning.tsx`;
compilation in `frontend/service/independentFilterCompiler.ps1`.
FreeHid, HID parsing, sample scheduling and platform output do not implement
these filtering decisions.

`tests/filter_dual_version_tests.cpp` retains old formula checks and compares
the frozen current path with production, sample by sample. Strength replay,
frontend migration and production compiler tests provide additional regression
coverage. Synthetic traces do not substitute for hardware/game testing.

## Change record

| Date | Change | Reason |
| --- | --- | --- |
| 2026-12-05 | Recorded reconstruction, branch/P corrections and peak-reference split | Define the old implementation without treating an incomplete draft as a full specification |
| 2026-12-05 | Recorded complete current-preset linkage above 60 | Preserve the tuning change and its validation scope |
| 2026-12-05 | Retired old UI option and isolated its code in test references | Follow comparative user testing while preserving reviewability |

Future changes should append their date, rationale and validation. Corrections
should identify what was corrected rather than erasing earlier design decisions.
