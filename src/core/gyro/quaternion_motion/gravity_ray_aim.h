// Copyright (c) 2026 SHUxBUTTERFLY
// Copyright (c) 2026 freeinput contributors
// SPDX-License-Identifier: MIT
#pragma once
#include "core/gyro/quaternion_motion/math.h"
#include <algorithm>
#include <cmath>

namespace mapper::core::quaternion_motion {
// Two relative angles from the actual measured Gyro increment. The pose is
// the fused reference BEFORE this sample; its subsequent gravity correction
// does not enter either Mouse angle.
struct GravityRayAngles {
    double horizontal{},vertical{};
    Vec3 start_ray{},predicted_ray{},world_rotation{};
};
inline GravityRayAngles gravity_ray_aim(Quat start,Vec3 measured_rotation) {
    start=unit(start);
    if(!finite(measured_rotation))throw std::invalid_argument("nonfinite Gyro rotation");
    GravityRayAngles out{};
    out.world_rotation=rotate(start,measured_rotation);
    // World +Y yaw turns body forward -Z toward world -X. Screen right is +X.
    out.horizontal=-out.world_rotation.y;
    out.start_ray=rotate(start,{0,0,-1});
    out.predicted_ray=rotate(start*exp_rotation(measured_rotation),{0,0,-1});
    const auto latitude=[](Vec3 ray){return std::asin(std::clamp(ray.y,-1.0,1.0));};
    out.vertical=latitude(out.predicted_ray)-latitude(out.start_ray);
    return out;
}
}
