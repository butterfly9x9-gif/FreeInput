# Axis deadzones and layout composition

FreeInput owns these transformations in portable Core. FreeHid and the standard HID descriptor/normalizer are unchanged. Layout composition stores references to original HID fields; it does not add fabricated device fields.

## Scalar processing order

1. Normalize the original channel using its unipolar/bipolar semantics.
2. Apply inner and outer deadzones. For magnitude r, the result is clamp((r-inner)/(1-inner-outer),0,1); retain the sign for bipolar input.
3. Test the directed mapping interval: start is excluded, end is included. This also applies to descending intervals such as 0 to -1.
4. Rescale progress within the interval and feed the chosen output consumer. Outside the mapping interval the binding is inactive, even though outside the outer deadzone the axis itself is saturated.

Old profiles without deadzones default to zero. The updated endpoint rule intentionally prevents a 0-to-1 interval from activating at rest.

## Layout composition

A layout can combine two to four physical axes in the UI. A bipolar source can cover horizontal or vertical motion. A half-direction source contributes nonnegative travel to left, right, up or down. Opposite contributions subtract; each resulting coordinate is clamped to [-1,1]. Unipolar sources are never recentered by treating their released value as negative full travel.

New composite IDs encode source IDs and directions, so changing/deleting the visual layout cannot redirect existing mappings. Existing Pair IDs remain readable. The compiler resolves all sources against the selected standard HID descriptor and writes typed Core source selectors. Core's source list is not limited to the UI's four-source limit.

`axisComposition.ts` implements layout intent and display evaluation. `controlLayoutCompiler.ps1` and the logical-profile compiler resolve descriptor selectors. `basic_stick_value` evaluates the same directional sum for ordinary axes, digital sectors, mouse motion and FlickStick. Missing source channels invalidate the composed value instead of silently substituting movement.

For a combined XY control, deadzones precede region gates. Output response curves are evaluated after gates; they do not change which region is selected. Angular boundaries partition adjacent sectors; radial range endpoints use (inner, outer].

## Verification

- Mixed two/three/four-source composition, neutral position, opposite cancellation.
- Display metadata survives saved layouts and raw-HID selection.
- Real parsed HID descriptor -> frontend compiler -> production profile validation for virtual stick, mouse and FlickStick.
- Scalar deadzones, endpoint inclusion/exclusion, reverse intervals and post-deadzone region evaluation.
- Existing analog, profile-document and application-composition regression tests.
