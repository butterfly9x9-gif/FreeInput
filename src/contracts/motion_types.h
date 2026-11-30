// Copyright (c) 2026 SHUxBUTTERFLY
// Copyright (c) 2026 freeinput contributors
// SPDX-License-Identifier: MIT
#pragma once
#include <cmath>
namespace mapper::core::quaternion_motion {
struct Vec3 { double x{}, y{}, z{}; };
inline bool finite(Vec3 a) { return std::isfinite(a.x)&&std::isfinite(a.y)&&std::isfinite(a.z); }
struct Quat { double w{1}, x{}, y{}, z{}; };
}
