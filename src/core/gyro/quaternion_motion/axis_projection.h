// Copyright (c) 2026 SHUxBUTTERFLY
// Copyright (c) 2026 freeinput contributors
// SPDX-License-Identifier: MIT
#pragma once
#include "core/gyro/quaternion_motion/math.h"

namespace mapper::core::quaternion_motion::detail {
inline double axis_horizontal_aim(Quat start, Vec3 body_step) {
    const auto up=rotate(conjugate(start),{0,1,0});
    // Screen right is negative rotation about world up. Keep Y/Z weights
    // unnormalized; X remains reserved for pitch in AxisSpace.
    return -(body_step.y*up.y + body_step.z*up.z);
}
}
