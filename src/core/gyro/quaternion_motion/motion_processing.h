#pragma once
#include "core/gyro/quaternion_motion/math.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace mapper::core::quaternion_motion {
// All speeds use body-local rad/s, before any gain. This is rotation processing,
// not the normalized scalar Axis Processing chain or a mouse-count conversion.
struct MotionProcessingConfig {
    double deadzone_rad_s{};
    double reduction_rad_s{};
    double sensitivity{1};
    double acceleration_start_rad_s{};
    double acceleration_full_rad_s{};
    double acceleration_max_multiplier{1};

    bool neutral() const noexcept {
        return deadzone_rad_s==0 && reduction_rad_s==0 && sensitivity==1 &&
               acceleration_max_multiplier==1;
    }
};

inline void validate_motion_processing(const MotionProcessingConfig& c) {
    const auto speed=[](double v){return std::isfinite(v)&&v>=0&&v<=1000;};
    if(!speed(c.deadzone_rad_s)||!speed(c.reduction_rad_s)||
       !speed(c.acceleration_start_rad_s)||!speed(c.acceleration_full_rad_s)||
       !std::isfinite(c.sensitivity)||c.sensitivity<0||c.sensitivity>16||
       !std::isfinite(c.acceleration_max_multiplier)||c.acceleration_max_multiplier<1||
       c.acceleration_max_multiplier>16||
       (c.acceleration_max_multiplier>1 &&
        (c.acceleration_full_rad_s<=c.acceleration_start_rad_s ||
         c.acceleration_start_rad_s<c.reduction_rad_s)))
        throw std::invalid_argument("invalid Quaternion Motion processing configuration");
}

inline Vec3 process_motion(Vec3 angular_velocity,const MotionProcessingConfig& c) noexcept {
    const auto speed=norm(angular_velocity);
    if(speed<=c.deadzone_rad_s)return {};
    const auto reduction=c.reduction_rad_s>0?std::min(speed/c.reduction_rad_s,1.0):1.0;
    double acceleration=1;
    if(c.acceleration_max_multiplier>1) {
        const auto span=c.acceleration_full_rad_s-c.acceleration_start_rad_s;
        const auto blend=std::clamp((speed-c.acceleration_start_rad_s)/span,0.0,1.0);
        acceleration+=(c.acceleration_max_multiplier-1)*blend;
    }
    return angular_velocity*(c.sensitivity*reduction*acceleration);
}
}
