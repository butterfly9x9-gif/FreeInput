#pragma once
#include <memory>
#include "core/mapping/chord_condition.h"
#include "core/gyro/filter/engine.h"
#include "core/touch/motion.h"

#include "contracts/output_frame.h"
#include "contracts/physical_frame.h"
#include "core/processing/processing.h"
#include "core/mapping/button_behavior.h"
#include "core/mapping/stick_processing.h"
#include "core/mapping/trigger_processing.h"
#include "core/mapping/flick_stick.h"
#include "core/gyro/arrival_cadence.h"
#include "core/gyro/calibration.h"
#include "core/gyro/posture.h"
#include "core/gyro/clutch.h"
#include "core/gyro/motion_shaping.h"
#include "core/gyro/target_mapping.h"
#include "core/gyro/quaternion_motion/pipeline.h"

#include <cstddef>
#include <cstdint>
#include <array>
#include <vector>
#include <map>
#include <optional>
#include <tuple>


namespace mapper::core {
struct ButtonEventBinding {
    std::size_t source_button{};
    EventKind output_kind{EventKind::Keyboard};
    std::uint16_t output_code{};
};

using BindingId = std::uint64_t;
// Caller-assigned portable instance token disambiguates identical devices.
struct SourceKey {
    input::DeviceIdentity identity{};
    std::uint64_t instance{};
    bool operator<(const SourceKey&) const noexcept;
};
enum class SourceKind : std::uint8_t { Button, Axis, Hat, Gyro, Sensor, TouchRegion, TouchClickRegion };
enum class TouchZone : std::uint8_t { Any, Left, Middle, Right };
enum class TargetKind : std::uint8_t { Button, Axis, Hat, Keyboard, MouseButton, Action, MouseMotion, Sensor, MouseWheel };
struct SourceReference {
    SourceKind kind{SourceKind::Button};
    std::size_t channel{};
    std::optional<SourceKey> device; // absent: separately owned contributions from all sources
    std::uint8_t hat_mask{1}; // any selected direction held; direct Hat ignores mask
    TouchZone touch_zone{TouchZone::Any}; // contact position across the declared touch surface
    // Optional logical identity selector, distinct from an exact live instance.
    // No protocol selection or platform locator is encoded here.
    std::optional<input::DeviceIdentity> identity;
    // Opt-in HID identity. A missing selector retains legacy numbered Profile
    // behavior; matching never depends on VID/PID or a platform HID handle.
    std::optional<HidFieldSelector> hid;
    std::optional<std::uint64_t> instance; // Profile-selected session source, independent of VID/PID
    bool matches(const SourceKey&) const noexcept;
    bool overlaps(const SourceReference&) const noexcept;
};
struct TargetReference {
    TargetKind kind{TargetKind::Button};
    std::size_t channel{};
    // Present for a virtual HID profile field. Numeric channels are retained
    // for legacy adapters and keyboard/mouse actions.
    std::optional<HidOutputSelector> hid;
    bool hid_relative{}; // relative target deltas are event barriers, never stale-state replacements
    std::uint8_t hat_mask{}; // 0: whole hat; 1/2/4/8: digital up/right/down/left
};
// Target-owned vector composition. Both axes belong to the same logical stick;
// contributors retain their own SourceKey and are recomputed on publication.
struct AxisComposition {
    TargetReference x, y;
};
using LayerId = std::uint32_t;
enum class LayerMode : std::uint8_t { Momentary, Toggle };
struct LayerActivation {
    LayerId layer{}; // nonzero, unique within profile
    SourceReference button;
    LayerMode mode{LayerMode::Momentary};
};
enum class TemporalMode : std::uint8_t { Direct, Tap, Hold };
struct BindingCondition {
    std::optional<LayerId> layer;
    std::vector<std::size_t> chord_buttons; // all held in this same SourceKey
    TemporalMode mode{TemporalMode::Direct};
    std::uint64_t threshold_ns{250'000'000}; // Tap: <; Hold: >=
};
struct ButtonBehaviorConfig {
    button_behavior::Action action{button_behavior::Action::Press};
    // Missing preserves the legacy group arbitration contract.
    std::optional<bool> interruptible;
    bool activator_contract{};
    button_behavior::Config timing;
    std::optional<chord_condition::Rule> chord_rule; // absent: legacy activator semantics
    std::vector<SourceReference> chord; // members in addition to this binding's source
};
using PostureConfig = posture::Config;
struct GyroConfig {
    gyro_filter::Config filter;
    std::optional<quaternion_motion::Config::VirtualImuTargets> virtual_imu;
    std::size_t horizontal_axis{1}, vertical_axis{0};
    int horizontal_sign{1}, vertical_sign{1};
    double horizontal_counts_per_radian{100}, vertical_counts_per_radian{100};
    std::uint64_t max_gap_ns{100'000'000}; // larger gaps rebase, never integrate downtime
    gyro_motion::Shaping shaping;
    std::optional<gyro_motion::AimShaping> aim_shaping;
    std::optional<gyro_motion::MouseMapping> mouse_mapping; // opt-in natural sensitivity
    std::optional<gyro_motion::JoystickMapping> joystick_mapping;
    std::optional<TargetReference> joystick_x_target; // explicit second consumer when Mouse is primary
    TargetReference joystick_y_target{TargetKind::Axis,1};
    std::optional<PostureConfig> posture;
};
// Explicit normalized axis semantics, not a device-specific trigger guess.
struct AxisDigitalConfig {
    processing::Domain domain{processing::Domain::Signed};
    int direction{1};
    double threshold{0.5}; // press at >= threshold, release below (no hysteresis)
    std::optional<double> release_threshold; // absent retains old stateless threshold
};
struct AxisComponentSource {
    SourceReference source;
    bool unipolar{}, vertical{};
    int sign{1};
    bool positive_half{};
};
struct StickProcessingConfig {
    SourceReference other_axis;
    bool unipolar_x{}, unipolar_y{};
    bool vertical{};
    stick_processing::Config shape;
    std::optional<std::array<double,4>> region; // raw radius bounds + bearing center/half-width
    bool region_magnitude{}; // gated radial magnitude as a unipolar target axis
    std::optional<std::array<double,2>> sector; // bearing center and half width, degrees
    std::vector<AxisComponentSource> sources; // directional source composition before shaping
};
struct FlickConfig {
    flick_stick::Config motion;
    double calibrated_counts_per_radian{}; // compiled from the shared Gyro 360 calibration, no UI override
};
struct CameraActionConfig {
    double counts_per_360{}, degrees{90};
    bool recenter{};
};
struct AxisMotionConfig {
    bool vertical{};
    int sign{1};
    double counts_per_second{200}; // at full deflection, after Processing
    std::uint64_t max_gap_ns{100'000'000};
};
struct HidRelativeMotionConfig {
    bool vertical{};
    int sign{1};
    double counts_per_unit{1};
};
struct TouchActionConfig {
    enum class Outside { Continue, Hold, Stop };
    Outside outside{Outside::Continue};
    touch::Rect region;
    touch::MotionConfig motion;
    enum class Mode { Contact, Click, MouseX, MouseY, StickX, StickY, Flick, SwipeUp, SwipeRight, SwipeDown, SwipeLeft };
    Mode mode{Mode::Contact};
    double gain{1000};
};
// Stateless gate/rescale shared by every scalar-axis consumer.
struct ScalarControlConfig {
    bool unipolar{};
    stick_processing::Config shape; // scalar magnitude uses the shared response math
    std::vector<AxisComponentSource> sources; // optional layout composition, before shaping
};
struct AxisRangeConfig {
    bool unipolar{};
    double start{}, end{1}; // directed endpoints; either direction is valid
    double inner{}, outer{}; // deadzones applied before evaluating the range
};
struct BasicBinding {
    BindingId id{}; // nonzero, unique within profile
    SourceReference source;
    TargetReference target;
    bool enabled{true};
    int priority{}; // analog/hat: higher priority, lower binding id, then SourceKey
    std::optional<processing::Chain> processing; // Axis -> Axis only; absent is exact pass-through
    BindingCondition condition;
    std::optional<GyroConfig> gyro;
    std::optional<AxisDigitalConfig> axis_digital;
    std::optional<AxisMotionConfig> axis_motion;
    std::optional<HidRelativeMotionConfig> hid_relative_motion;
    std::optional<ButtonBehaviorConfig> button_behavior;
    std::optional<StickProcessingConfig> stick_processing;
    std::optional<trigger_processing::Config> trigger_processing;
    std::optional<AxisRangeConfig> axis_range;
    std::optional<ScalarControlConfig> scalar_control;
    std::optional<stick_processing::Config> output_curve;
    std::optional<FlickConfig> flick;
    std::optional<CameraActionConfig> camera_action;
    std::optional<TouchActionConfig> touch_action;
};
struct RawImuConfig {
    std::uint64_t id{};
    HidFieldSelector gyro_field, accel_field;
    quaternion_motion::Config::VirtualImuTargets virtual_imu;
    bool operator==(const RawImuConfig&) const = default;
};
struct GyroClutchConfig { SourceReference source; gyro_clutch::Settings settings; };
struct BasicProfile {
    std::optional<GyroClutchConfig> gyro_clutch;
    std::vector<RawImuConfig> raw_imu;
    std::vector<BasicBinding> bindings;
    bool numbered_passthrough{};
    std::vector<LayerActivation> layers;
    std::vector<quaternion_motion::Config> quaternion_motions; // opt in, independently configured six-axis streams
    std::vector<AxisComposition> axis_compositions;
    // Filled by the compiler; neutral target declarations, independent of
    // which Mapping or motion producer supplies their values.
    std::map<std::uint64_t,quaternion_motion::Config::VirtualImuTargets> compiled_imu;
    std::vector<TargetReference> compiled_targets;
    std::vector<AxisComposition> compiled_axis_compositions;
};
// BasicProfile is the authoring model; its typed bindings and validated Chain
// are also the executable representation. Compilation adds checked ownership,
// binding lookup and plan-wide flags, not another algorithm representation.
class CompiledPlan {
public:
    const BasicProfile& configuration() const noexcept { return *configuration_; }
    bool requires_logical_order() const noexcept { return timed_; }
    std::optional<std::size_t> binding_index(BindingId) const noexcept;
    void swap(CompiledPlan&) noexcept;
private:
    explicit CompiledPlan(BasicProfile);
    friend CompiledPlan compile_profile(BasicProfile);
    friend class CoreProcessor;
    std::shared_ptr<BasicProfile> configuration_;
    std::map<BindingId, std::size_t> binding_indices_;
    bool timed_{};
};
// Throws invalid_argument with a diagnostic; never drops invalid bindings.
CompiledPlan compile_profile(BasicProfile);
// Pure enabled-target demand for output-route preflight. No input samples or
// platform/backend objects are consulted.
UnifiedOutputFrame target_requirement_frame(const CompiledPlan&);

} // namespace mapper::core
