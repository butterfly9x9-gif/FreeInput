# Filter algorithms and tuning

Status: the product UI now exposes only Off / On for each module. See
[design history](FILTER_DESIGN_HISTORY.md) ([中文](FILTER_DESIGN_HISTORY.zh-CN.md))
for the decision and migration policy. The old algorithm is frozen in `tests/reference/retired_filter` for regression
replay only; it is not compiled into the product. Direct native old-algorithm
configurations are rejected and must be migrated through the UI.
Native Profile schema numbers and strength-table revisions are separate from
algorithm names. Existing native schema 1–5 profiles keep their historical behavior.

## Current WDP

The existing time-window algorithm is retained: amplitude-weighted directional
coherence, confirmed reversal events, two independently accumulated strengths,
and smooth mixing of whole-input and residual corrections. The old preset at
100 is the current slider's 60. Only the multi-parameter trajectory is available in the UI; no curve-family
selector is shown. Existing explicit/custom values are retained. Moving the
slider applies the current joint preset.
Above 60, all ten WDP parameters, all five Peak Stop parameters and the shared
correction cap continue moving in their previous joint-curve directions.
Time/rate values interpolate geometrically; mix fractions and strength/correction
limits interpolate linearly. Levels 0–60 remain identical to the prior table.
The extension is deliberately bounded: for example the Peak Stop attenuation
cap continues from 0.8 to 0.82 while peak memory, braking history and thresholds
also change. A slider maximum does not mean every field reaches its allowed
maximum. This avoids unnecessarily deepening stop/release jumps.
The current five-scene regression set shows no greater-than-1% adjacent-level
increase in unwanted-motion RMS or output roughness at the checked levels;
this is not a guarantee for every motion. 0 is the weakest preset, not bypass.
The old algorithm and output timing were unchanged by that preset revision.
Earlier preset revisions for the current algorithm retain their numerical values and are marked
custom. Moving the current slider applies the complete revised trajectory.

Migration copies effective parameters, converts the displayed level by 0.6,
and marks the result custom. Combined legacy settings are copied into both
modules without recalculating values. The final correction cap is shared.

## Old WDP (test reference)

This implements the clarified early design, not a verbatim copy of the earlier
incomplete document. It operates on two-dimensional aim-rate samples after
input normalization/timeline reconstruction. It does not count transport packets
or output ticks as additional observations.

For each sample x:

1. `B = B_previous + lambda * (x - B_previous)`; initialize B to the first x.
2. `R = x - B`. Both x and R have separate windows of N observations.
3. `W = clamp(RMS / reference_speed, 0, 1)`.
4. `D = norm(mean(unit directions))`. Zero vectors contribute zero direction.
5. Opposite successive nonzero directions count as reversals. Zero samples do
   not create events; their sample positions still contribute elapsed spacing.
6. At least three reversals are needed to compare two intervals:
   `P = mean_interval/(mean_interval + population_stddev_interval)`.
   There is no division by sample count or reversal-density factor.
7. `cx = (1-Wx)*(1-Dx)*Px`, likewise `cr` for the residual.
8. Select exactly one branch using raw directional coherence: `Dx < D0` uses
   `c = cx`; `Dx >= D0` uses `c = cr`. D0 defaults to 0.7 as a tunable test
   starting point, and is not changed by either strength slider.
9. On a branch change or `abs(c-c_previous) > delta`, reset continuous time T
   and strength to zero. Otherwise accumulate actual sample duration into T.
   `s = min(strength_limit, c*(1-exp(-T/rise_tau)))`.
10. Whole-input branch: `y_candidate = (1-s)*x`. Residual branch:
    `y_candidate = B+(1-s)*R`. Evidence and output actions are not mixed.

Both sample histories remain warm across branch changes; only the selected
one affects output. Resetting entry prevents inheritance of a different
branch's suppression, but does not mathematically guarantee a continuous
output at threshold crossings. No hidden hysteresis threshold is added.

N, WDP reference speed, D threshold, lambda, confidence tolerance, entry time and maximum WDP
strength are editable. B estimates slow motion; it is not proof of intention.
The initial old values and slider trajectory are test starting points, not
hardware-calibrated recommendations or a guarantee that suppression increases
monotonically for every motion trace.

## Old Peak Stop (test reference)

`p = max(norm(x), previous_p * exp(-1/N))`. Only N has a shared owner with WDP
old, even when WDP is off or current. Peak Stop has its own minimum peak V; changing
WDP reference speed cannot change V. These settings do not change WDP current.

The request is:

`smoothstep(V, 2V, p) * (1 - smoothstep(0.15, 0.45, norm(x)/p))`.

There is no historical-speed lookback and no dedicated strength multiplier.
The old slider lowers V from 60 to 10 degrees/s as strength increases; it never
raises the trigger threshold. It also shortens confirmation and updates the
shared sample window/correction cap.
The existing prerequisites remain: positive speeds, current speed not exceeding
the preceding speed, direction cosine at least 0.3. A positive request must
persist for the confirmation time; any zero request resets that timer. This is
a duration gate, not buffered input or gradual entry.

The shared sample window controls peak decay, not a hard cutoff: after N samples
an unrefreshed peak retains exp(-1) of its value. Hence fixed N intentionally has
different wall-clock memory at different motion sampling rates.

## Composition and settings ownership

WDP's candidate is multiplied by `(1-stop_strength)`. One final shared safety
projection limits correction relative to the original input, prevents amplitude
amplification and outputs exactly zero for zero input. Old WDP preserves B only
in the residual branch before this projection. Peak Stop may attenuate the
whole candidate.

Shared settings are displayed once. Changing a slider that owns a shared value
updates the shared value and marks the other module's presets custom. Turning a module off preserves its settings. Opening an old-algorithm draft in
the current UI restores its saved current-algorithm settings, preserves archived
old parameters and the shared correction cap, and displays a migration notice.
Sample-count controls are no longer exposed in the product UI. Speed
reference belongs to WDP; minimum peak belongs to Peak Stop. The old D threshold
is now archived rather than exposed.
UI settings schema 2 migrates earlier schema 1's shared speed into both new
owners without overwriting saved numerical values. Previous preset revisions
are marked custom; moving a slider explicitly applies the revised trajectory.
The native parameter schema remains 6, with an optional `direction_threshold`
field defaulting to 0.7, retained for historical data decoding. It cannot select
the old algorithm in production. Current/native schema 1–5 behavior is unchanged.

Old reference: `tests/reference/retired_filter/sample_intent.h`.
Production: `src/core/gyro/filter/engine.h` (current algorithm only).
The descriptor parser, FreeHid and platform output adapters do not implement
these algorithms. Draft adaptation is in `filterModel.ts` and
`independentFilterCompiler.ps1`; strict formal decoding is in
`src/config/profile_document.cpp`.

## Verification

`filter_dual_versions` checks formulas, equal-direction weighting, reversal
regularity independent of reversal density, branch selection/reset, measured
10 Hz tremor suppression, independent peak reference, sample-based decay, current
equivalence and every
current/old combination in the frozen reference at 125, 200, 1000 and 8000 motion
samples per second. The live current engine is compared sample by sample with
the frozen current path across native schemas 1–6; old IDs are rejected by production.
`tests/frontend-filter-modules.mjs` checks migration, slider anchors, shared
settings and rendering; `tests/frontend_filter_modules.ps1` checks both spatial
routes through the production compiler and native Profile parser.

`filter_strength_extension` replays five synthetic scenes (one-axis tremor,
travel with tremor, irregular two-axis tremor, braking tail and constant travel)
at 125/200/1000 Hz and levels 60/70/80/90/100. It checks unwanted-motion RMS and
sample-to-sample output roughness. Peak Stop is evaluated on post-stop motion,
not the desired deceleration preceding it. These are regression fixtures, not
a claim of monotonic perceived smoothness on every real motion.
The current trajectory is reproducible with `tools/generate-filter-strength-v3.py`.
