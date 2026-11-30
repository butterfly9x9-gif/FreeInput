#pragma once
#include "core/gyro/quaternion_motion/math.h"
#include <cstdint>

namespace mapper::core::quaternion_motion {
// Evidence for a gravity-dependent output, separate from the attitude estimate.
// Only compare continuous measurements from this source and clock segment.
struct GravityEvidence {
    bool seen{},zero{},stable_direction{},stable_component{};
    Vec3 component_axis{};
    double initial_component{};
    std::uint64_t first{},last{},segment{};
    Vec3 anchor{};
    Quat rotation{};
    void observe(Vec3 gyro,Vec3 accel,std::uint64_t time,std::uint64_t clock_segment,std::uint64_t max_gap);
};
} // namespace mapper::core::quaternion_motion
