// Copyright (c) 2026 SHUxBUTTERFLY
// Copyright (c) 2026 freeinput contributors
// SPDX-License-Identifier: MIT
#pragma once
#include "core/gyro/quaternion_motion/axis_projection.h"
#include "core/gyro/quaternion_motion/gravity_ray_aim.h"

namespace mapper::core::quaternion_motion {
// Y/Z gravity-weighted horizontal rotation and local X vertical rotation.
inline GravityRayAngles axis_space_aim(Quat start, Vec3 body_step) {
    auto out=gravity_ray_aim(start,body_step);
    out.horizontal=detail::axis_horizontal_aim(start,body_step);
    out.vertical=body_step.x;
    return out;
}
}
