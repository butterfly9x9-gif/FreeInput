#pragma once
#include <algorithm>
#include <cmath>
#include <numbers>

namespace mapper::core::geometry {
// +X right, +Y down. Bearings are clockwise from up.
constexpr double rad=std::numbers::pi/180;
struct Vec {
    double x{},y{};
    double length() const {return std::hypot(x,y);}
    double bearing() const {return std::fmod(std::atan2(x,-y)/rad+360,360);}
};

inline Vec unit_disk(Vec v) noexcept {
    const double scale=std::max(1.,v.length());
    return {v.x/scale,v.y/scale};
}
}
