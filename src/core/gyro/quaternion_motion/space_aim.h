// Copyright (c) 2026 SHUxBUTTERFLY
// Copyright (c) 2026 freeinput contributors
// SPDX-License-Identifier: MIT
#pragma once
#include "core/gyro/quaternion_motion/axis_ray_aim.h"
#include "core/gyro/quaternion_motion/axis_space_aim.h"

namespace mapper::core::quaternion_motion {
enum class RayStrategy { Legacy, UsbLatitude, LocalPitch };

inline GravityRayAngles space_aim(RayStrategy strategy, Quat start, Vec3 body_step) {
    // Preserve the historical dispatcher, including its Legacy fallback.
    // The production Legacy path calls gravity_ray_aim directly.
    return strategy==RayStrategy::LocalPitch
        ? axis_space_aim(start,body_step) : axis_ray_aim(start,body_step);
}
}
