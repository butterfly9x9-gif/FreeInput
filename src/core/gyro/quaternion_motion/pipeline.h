#pragma once
#include "core/gyro/quaternion_motion/attitude.h"
#include "core/gyro/quaternion_motion/gravity_evidence.h"
#include "core/gyro/quaternion_motion/trajectory.h"
#include "core/gyro/quaternion_motion/spherical_direction.h"
#include "core/gyro/quaternion_motion/laser_pointer.h"
#include "core/gyro/quaternion_motion/local_equator.h"
#include "core/gyro/quaternion_motion/space_aim.h"
#include "core/gyro/quaternion_motion/aim_matched_imu.h"
#include "core/gyro/arrival_cadence.h"
#include "core/gyro/filter/engine.h"
#include "core/gyro/target_mapping.h"
#include "contracts/hid_field_identity.h"
#include "contracts/motion_result.h"
#include "contracts/physical_frame.h"
#include <cstdint>
#include <map>
#include <optional>
#include <tuple>
#include <vector>

namespace mapper::core { struct SourceState;struct SourceKey; }
namespace mapper::core::quaternion_motion {
// Input Protocol Adapters provide the standardized body frame. The legacy
// transform and verification fields below are retained solely for isolated
// diagnostic candidates and saved-Profile compatibility, never production.
struct Config {
    struct VirtualImuTargets {
        HidOutputSelector accel_x,gyro_x; // Y/Z retain the same HID identity except Usage
        std::optional<AimMatch> aim_match;
        auto operator<=>(const VirtualImuTargets&) const = default;
    };
    struct LaserConfig {
        enum class Target { Mouse, Joystick, Imu } target{Target::Mouse};
        double max_angle_rad{};
        double stick_full_scale_rad{};
        int horizontal_sign{1},vertical_sign{1};
        bool gravity_horizontal_fallback{}; // experiment only; default A path unchanged
        bool local_equator_mouse{}; // independent C experiment
        bool gravity_ray_mouse{};
        RayStrategy strategy{RayStrategy::Legacy};
    };
    std::uint64_t id{};
    HidFieldSelector gyro_field;
    HidFieldSelector accel_field;
    Quat sensor_to_body{};
    bool sensor_frame_verified{};
    double rotation_gain{1};
    MotionProcessingConfig motion_processing;
    gyro_motion::Shaping shaping;
    gyro_filter::Config filter;
    std::optional<gyro_motion::AimShaping> aim_shaping;
    std::optional<gyro_motion::MouseMapping> mouse_mapping;
    std::optional<gyro_motion::JoystickMapping> joystick_mapping;
    std::optional<LaserConfig> laser_pointer;
    std::size_t joystick_x{},joystick_y{1}; // numbered output axes; distinct per selected target
    std::optional<HidOutputSelector> joystick_x_hid,joystick_y_hid;
    double native_imu_rotation_multiplier{1};
    std::optional<VirtualImuTargets> virtual_imu;
    double gravity_correction_per_second{2};
    double mouse_counts_per_radian{};
    std::uint64_t max_gap_ns{100'000'000};
};
void validate_imu_targets(const Config::VirtualImuTargets&);

class Pipeline {
public:
    static void validate(const Config&);
    // Diagnostic candidates may test a hypothetical mounting rotation in a
    // fake-output session; production Profiles accept only identity here.
    static void validate_candidate(const Config&);
    std::vector<Result> consume(const Config&,const SourceKey&,const SourceState&,
                                bool diagnostics=false,bool capture_raw=false);
    void erase(const SourceKey&);
    void clear() noexcept { states_.clear(); }
    void swap(Pipeline& other) noexcept {states_.swap(other.states_);}
    void inherit_sensors(const Pipeline&,const std::vector<Config>& previous,const std::vector<Config>& next);
private:
    using Key=std::tuple<std::uint16_t,std::uint16_t,std::uint16_t,std::uint16_t,std::uint16_t,std::uint16_t,
                         std::uint16_t,std::uint64_t,std::uint64_t,std::uint16_t,std::uint8_t>;
    struct State {
        // Engines are local to one source/binding. Legacy transported mouse
        // and chart-stick projections have different coordinates, hence states.
        std::vector<gyro_filter::Engine> filters=std::vector<gyro_filter::Engine>(2);
        std::optional<std::tuple<int,bool,bool,bool,int,int>> projection;
        GravityEvidence gravity_evidence;
        input::SensorTiming evidence_basis{input::SensorTiming::Unspecified};
        std::optional<std::uint64_t> missing_accel_since;
        std::uint64_t last_missing_arrival{};
        MatchedTrajectory matched;
        Attitude attitude;
        Trajectory trajectory;
        Trajectory native_trajectory;
        SphericalDirection direction;
        LaserPointer laser;
        LocalEquator local_equator;
        double gravity_ray_x{},gravity_ray_y{}; // diagnostic accumulated angles, not pose truth
        ArrivalCadence cadence;
        Quat previous_virtual{};
        Quat previous_physical{}; // fused reference at the preceding measurement
        Quat previous_native{};
        std::uint64_t time{},segment{},last_host{},trajectory_segment{};
        input::SensorTiming basis{input::SensorTiming::Unspecified};
        bool initialized{},rebase_output{};
    };
    static void reset_projection(State&);
    std::map<Key,State> states_;
};
}
