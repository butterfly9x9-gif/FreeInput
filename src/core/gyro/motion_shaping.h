#pragma once
#include "core/mapping/response_segment.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <optional>
#include <stdexcept>

namespace mapper::core::gyro_motion {
// Stateless body-local angular-velocity shaping. All internal speeds are rad/s.
enum class Curve { Linear, Convex, Concave };
struct Shaping {
    double deadzone_rad_s{};
    double reduction_end_rad_s{};
    double acceleration_min_rad_s{20*std::numbers::pi/180};
    double acceleration_max_rad_s{200*std::numbers::pi/180};
    double acceleration_max_multiplier{1};
    Curve curve{Curve::Linear};
    double curve_strength{2};
    std::optional<std::array<double,2>> control_point; // normalized speed, normalized gain
    std::array<double,2> segment_bends{}; // before/after control point; zero is linear
    bool control_point_smooth{};
    bool boundary_smooth{}; // zero gain slope where acceleration joins each plateau
    bool operator==(const Shaping&) const = default;
    bool neutral() const noexcept {
        return deadzone_rad_s==0 && reduction_end_rad_s==0 && acceleration_max_multiplier==1;
    }
};
inline void validate(const Shaping& c) {
    for(double bend:c.segment_bends)if(!response_segment::valid(bend))
        throw std::invalid_argument("invalid acceleration segment bend");
    if(!c.control_point&&(c.segment_bends[0]!=0||c.segment_bends[1]!=0||c.control_point_smooth))
        throw std::invalid_argument("acceleration segment bends require a control point");
    if(c.control_point){const auto [x,y]=*c.control_point;
        if(!std::isfinite(x)||!std::isfinite(y)||x<=0||x>=1||y<0||y>1)
            throw std::invalid_argument("invalid acceleration control point");
    }
    constexpr double maximum=2000*std::numbers::pi/180;
    const auto speed=[](double x){return std::isfinite(x)&&x>=0&&x<=maximum;};
    if(!speed(c.deadzone_rad_s)||!speed(c.reduction_end_rad_s)||
       !speed(c.acceleration_min_rad_s)||!speed(c.acceleration_max_rad_s)||
       (c.reduction_end_rad_s>0&&c.reduction_end_rad_s<=c.deadzone_rad_s)||
       c.acceleration_max_rad_s<=c.acceleration_min_rad_s||
       !std::isfinite(c.acceleration_max_multiplier)||c.acceleration_max_multiplier<1||
       c.acceleration_max_multiplier>16||!std::isfinite(c.curve_strength)||
       c.curve_strength<1||c.curve_strength>5||
       (c.curve!=Curve::Linear&&c.curve!=Curve::Convex&&c.curve!=Curve::Concave))
        throw std::invalid_argument("invalid Gyro Motion Shaping configuration");
}
inline double reduction_gain(double speed,double deadzone,double end) noexcept {
    if(speed<=deadzone)return 0;
    return end>0 ? std::clamp((speed-deadzone)/(end-deadzone),0.0,1.0) : 1.0;
}
inline double acceleration_gain(double v,const Shaping& c) noexcept {
    double acceleration=1;
    if(c.acceleration_max_multiplier>1) {
        const double x=std::clamp((v-c.acceleration_min_rad_s)/
            (c.acceleration_max_rad_s-c.acceleration_min_rad_s),0.0,1.0);
        double curve=c.curve==Curve::Convex?std::pow(x,c.curve_strength):
            c.curve==Curve::Concave?1-std::pow(1-x,c.curve_strength):x;
        if(c.control_point){const auto [mx,my]=*c.control_point;
            struct Knot{double x,y,bend;bool smooth;};
            const std::array<Knot,3> points{{{0,0,c.segment_bends[0],false},{mx,my,c.segment_bends[1],c.control_point_smooth},{1,1,0,false}}};
            curve=x<=mx?response_segment::between(points,0,x/mx,c.boundary_smooth,false):response_segment::between(points,1,(x-mx)/(1-mx),false,c.boundary_smooth);
        }
        else if(c.boundary_smooth)curve=x*x*(3-2*x);
        acceleration+=(c.acceleration_max_multiplier-1)*curve;
    }
    return acceleration;
}
inline std::array<double,3> shape(std::array<double,3> w,const Shaping& c) noexcept {
    const double v=std::hypot(w[0],w[1],w[2]);
    const double gain=reduction_gain(v,c.deadzone_rad_s,c.reduction_end_rad_s)*acceleration_gain(v,c);
    return {w[0]*gain,w[1]*gain,w[2]*gain};
}
enum class AimMode { Circular, Elliptical, PerAxis };
struct AimShaping {
    Shaping common;
    double legacy_projection_gain{1}; // non-linear, pre-projection compatibility for old spatial profiles
    AimMode mode{AimMode::Circular};
    std::array<double,2> deadzone{}, end{}, sensitivity{1,1};
    bool operator==(const AimShaping&) const = default;
};
inline void validate(const AimShaping& c) {
    validate(c.common);
    if(c.mode!=AimMode::Circular && c.mode!=AimMode::Elliptical && c.mode!=AimMode::PerAxis)
        throw std::invalid_argument("invalid 2D aim shaping mode");
    if(!std::isfinite(c.legacy_projection_gain) || c.legacy_projection_gain<0 || c.legacy_projection_gain>16)
        throw std::invalid_argument("invalid legacy spatial projection gain");
    for(unsigned i=0;i<2;++i){
        auto axis=c.common;
        axis.deadzone_rad_s=c.deadzone[i];
        axis.reduction_end_rad_s=c.end[i];
        validate(axis);
        if(!std::isfinite(c.sensitivity[i]) || c.sensitivity[i]<0 || c.sensitivity[i]>16)
            throw std::invalid_argument("invalid 2D aim sensitivity");
    }
    if(c.mode==AimMode::Elliptical && ((c.end[0]==0)!=(c.end[1]==0)))
        throw std::invalid_argument("Elliptical reduction must be enabled on both axes or neither");
}
inline AimShaping legacy_aim(const Shaping& common,double sensitivity) noexcept {
    AimShaping aim{common};
    aim.sensitivity.fill(sensitivity);
    return aim;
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
inline std::array<double,2> aim_rate(std::array<double,2> rate,const AimShaping& c) noexcept {
    const double speed=std::hypot(rate[0],rate[1]);
    if(!(speed>0) || !std::isfinite(speed))return {};
    const double acceleration=acceleration_gain(speed,c.common);
    double d=c.common.deadzone_rad_s,r=c.common.reduction_end_rad_s;
    if(c.mode==AimMode::Elliptical){
        const std::array<double,2> u{rate[0]/speed,rate[1]/speed};
        d=directional_radius(u,c.deadzone);
        r=directional_radius(u,c.end);
    }
    for(unsigned i=0;i<2;++i){
        const double gain=c.mode==AimMode::PerAxis
            ? reduction_gain(std::abs(rate[i]),c.deadzone[i],c.end[i])
            : reduction_gain(speed,d,r);
        rate[i]*=gain*acceleration*c.sensitivity[i];
    }
    return rate;
}
}
