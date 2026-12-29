#pragma once
#include <algorithm>
#include <array>
#include <cmath>

namespace mapper::core::geometry {
enum class Shape {Round,Ellipse,Axial};
inline double reduction_gain(double speed,double deadzone,double end) noexcept {
    if(speed<=deadzone)return 0;
    return end>0 ? std::clamp((speed-deadzone)/(end-deadzone),0.0,1.0) : 1.0;
}
inline double directional_radius(std::array<double,2> u,std::array<double,2> r) noexcept {
    if(r[0]==r[1])return r[0];
    if(u[0]==0)return r[1];
    if(u[1]==0)return r[0];
    // Both direction components are nonzero here. A collapsed ellipse
    // intersects this ray only at the origin. Axis-aligned rays returned above.
    const double scale=std::min(r[0],r[1]);
    if(scale==0)return 0;
    // Scale the inverse-radius calculation to avoid overflowing for tiny radii.
    return scale/std::hypot(u[0]*(scale/r[0]),u[1]*(scale/r[1]));
}
}
