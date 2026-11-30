#pragma once
#include "contracts/motion_types.h"
#include "contracts/angular_motion.h"
#include <cstdint>
#include <array>
namespace mapper::core::quaternion_motion {
struct VirtualImu {Vec3 gyro_rad_s{},accel_m_s2{};};
struct RelativeDirection {double horizontal{},vertical{};};
struct LaserPoint {
    double x{},y{},dx{},dy{};
    // Mouse horizontal arc in a tangent frame parallel-transported with the
    // forward ray. The joystick keeps the previously validated chart delta.
    double mouse_dx{},mouse_x{};
    double attitude_step_rad{};
    bool mouse_chart_unstable{};
    double mouse_a_dx{};
    double gravity_horizontal_dx{};
    double gravity_horizontal_radius{};
    bool gravity_horizontal_used{};
    bool gravity_horizontal_switched{};
    bool gravity_horizontal_unreliable{};
    double mouse_b_dx{},local_equator_dx{},local_ray_step{};
    Vec3 local_up{},local_right{};
    bool local_polar{},local_switched{},local_reanchored{};
    double gravity_ray_dx{},gravity_ray_dy{};
    bool gravity_ray_mode{};
    Vec3 gravity_ray_start{},gravity_ray_predicted{},gravity_ray_world_rotation{};
    Vec3 transported_right{};
    double raw_delta_longitude_rad{};
    int chart_sheet{};
    bool chart_changed{};
    Vec3 forward{};
    double horizontal_angle_rad{},vertical_angle_rad{};
    std::uint64_t reference_id{};
    bool valid{},edge_saturated{};
};
enum class TimeBasis : std::uint8_t {DeviceMeasurement, ArrivalEstimated};
struct Result {
    std::array<std::uint16_t,7> source_id{};
    std::uint64_t source_instance{};
    std::uint64_t motion_id{}; // Config::id, disambiguates multiple virtual trajectories
    Quat physical{},virtual_rotation{};
    Quat imu_virtual_rotation{}; // target-specific pose if native IMU rotation multiplier differs
    VirtualImu imu{};
    RelativeDirection direction_delta{};
    std::array<double,2> aim_filter_input{},aim_filter_output{}; // pre-shaping rad/s, accepted interval only
    gyro_motion::AngularMotion2D gravity_ray_motion{}; // exactly one per accepted measured Gyro sample
    double filtered_chart_vertical{};
    bool has_filtered_chart{};
    LaserPoint laser{}; // continuous longitude history and latitude interval delta, in radians
    std::uint64_t timestamp_ns{}; // device-local measurement or Core estimated timeline
    double interval_seconds{}; // actual consecutive measurement interval; zero for segment baseline
    std::uint64_t host_arrival_ns{};
    std::uint64_t source_report_sequence{};
    std::uint16_t sample_ordinal{};
    std::uint64_t clock_segment{}; // source measurement-clock segment, or 1 for Host estimate
    std::uint64_t trajectory_segment{}; // increments on every attitude/trajectory rebase
    TimeBasis time_basis{TimeBasis::ArrivalEstimated};
    bool has_imu{};
    bool aim_matched_imu{};
    // Populated only in the isolated diagnostic session, from the same
    // accepted sample consumed by the production estimator.
    Vec3 diagnostic_raw_gyro{},diagnostic_calibrated_gyro{},diagnostic_raw_accel{};
    std::uint16_t diagnostic_ordinal{};
    std::uint64_t diagnostic_sequence{};
    bool diagnostic_values{};
    double diagnostic_frame_mouse_x{},diagnostic_frame_mouse_y{};
    std::int32_t diagnostic_frame_stick_x{},diagnostic_frame_stick_y{};
    bool diagnostic_frame_output{};
};
}
