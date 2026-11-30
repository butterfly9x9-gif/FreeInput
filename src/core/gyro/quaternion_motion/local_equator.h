#pragma once
#include "core/gyro/quaternion_motion/math.h"
#include <cmath>

namespace mapper::core::quaternion_motion {
// Experimental Mouse-only endpoint coordinates. The gravity tangent is used
// away from the poles; a transported tangent carries the otherwise undefined
// direction through a small polar cap. No orientation or output timer lives here.
struct LocalEquatorPoint {
    double dx{},dy{},x{},ray_step{};
    Vec3 up{},right{};
    bool polar{},switched{},reanchored{};
};

class LocalEquator {
public:
    void reset() noexcept { *this={}; }
    LocalEquatorPoint update(Quat orientation) {
        const auto ray=rotate(unit(orientation),{0,0,-1});
        const auto horizontal=std::hypot(ray.x,ray.z);
        const auto latitude=std::atan2(ray.y,horizontal);
        LocalEquatorPoint point{};
        if(!initialized_) {
            up_=gravity_up(ray);
            polar_=horizontal<=enter_radius;
            previous_ray_=ray;previous_latitude_=latitude;initialized_=true;
            point.up=up_;point.right=cross(ray,up_);point.polar=polar_;
            return point;
        }
        const auto start=previous_ray_;
        const auto start_horizontal=std::hypot(start.x,start.z);
        const bool was_polar=polar_;
        // Do not normalize the vanishing gravity projection at a pole.
        // Once inside, retain the transported frame until safely outside.
        if(start_horizontal>=exit_radius) {
            up_=gravity_up(start);
            polar_=false;
            point.reanchored=was_polar;
        } else if(start_horizontal<=enter_radius || polar_) {
            up_=unit(up_-start*dot(up_,start));
            polar_=true;
        } else {
            up_=gravity_up(start);
            polar_=false;
        }
        const auto right=unit(cross(start,up_));
        point.dx=std::atan2(dot(ray,right),dot(ray,start));
        point.dy=latitude-previous_latitude_;
        point.ray_step=std::atan2(norm(cross(start,ray)),dot(start,ray));
        point.up=up_;point.right=right;point.polar=polar_;
        point.switched=polar_!=was_polar;
        x_+=point.dx;point.x=x_;
        // Minimal rotation of the ray parallel-transports the tangent without
        // using controller Roll. A 180-degree single-step ray is ambiguous;
        // the actual high-rate trajectory supplies intermediate samples.
        const auto axis=cross(start,ray);
        const auto size=norm(axis);
        if(size>1e-12)up_=rotate(exp_rotation(axis*(point.ray_step/size)),up_);
        up_=unit(up_-ray*dot(up_,ray));
        previous_ray_=ray;previous_latitude_=latitude;
        return point;
    }
private:
    static constexpr double enter_radius=0.005,exit_radius=0.01;
    static Vec3 gravity_up(Vec3 ray) {
        const Vec3 gravity{0,1,0};
        auto up=gravity-ray*dot(gravity,ray);
        if(norm(up)<enter_radius) {
            // Only used for an initial near-pole reference. Longitude is
            // undefined there; world Z is a deterministic, tangent gauge.
            const Vec3 gauge{0,0,1};
            up=gauge-ray*dot(gauge,ray);
        }
        return unit(up);
    }
    Vec3 previous_ray_{},up_{};
    double previous_latitude_{},x_{};
    bool initialized_{},polar_{};
};
}
