#pragma once
#include "core/gyro/quaternion_motion/math.h"
#include <array>
#include <cstdint>

namespace mapper::core::quaternion_motion {
// Evidence for a gravity-dependent output, separate from the attitude estimate.
// Only compare continuous measurements from this source and clock segment.
struct GravityEvidence {
    bool verified{};
    bool seen{},zero{},stable_direction{},stable_component{};
    Vec3 component_axis{};
    double initial_component{};
    std::uint64_t first{},last{},segment{};
    Vec3 anchor{};
    Quat rotation{};
    void observe(Vec3 gyro,Vec3 accel,std::uint64_t time,std::uint64_t clock_segment,std::uint64_t max_gap);
private:
    bool fixed_axis_seen_{};
    std::uint64_t fixed_axis_last_{},fixed_axis_segment_{};
    std::array<std::uint64_t,3> fixed_axis_since_{};
    std::array<std::array<unsigned,3>,3> other_axis_changes_{};
    Vec3 fixed_axis_previous_{};
    bool agreement_seen_{};
    std::uint64_t agreement_first_{},agreement_last_{},agreement_segment_{};
    Vec3 agreement_anchor_{},agreement_accel_{};
    Quat agreement_rotation_{};
    std::array<unsigned,3> component_changes_{};
    Vec3 previous_accel_{};
};
} // namespace mapper::core::quaternion_motion
