#pragma once
#include "contracts/angular_motion.h"
#include "core/gyro/game_response.h"
#include <optional>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <stdexcept>

namespace mapper::core::gyro_motion {
struct MouseMapping {
    double game_counts_per_360{}; // zero means no game calibration and no mouse output
    double natural_sensitivity{1};
};
inline void validate(const MouseMapping& c) {
    if(!std::isfinite(c.game_counts_per_360)||c.game_counts_per_360<0||c.game_counts_per_360>10'000'000||
       !std::isfinite(c.natural_sensitivity)||c.natural_sensitivity<0||c.natural_sensitivity>16)
        throw std::invalid_argument("invalid Gyro Mouse Mapping");
}
inline double counts_per_radian(const MouseMapping& c) noexcept {
    return c.game_counts_per_360*c.natural_sensitivity/(2*std::numbers::pi);
}
struct JoystickMapping {
    double min_rad_s{};
    double max_rad_s{std::numbers::pi};
    double inner_radius{}; // normalized signed-stick radius, not a gyro deadzone
    double outer_radius{1};
    std::optional<GameResponse> game_response;
    bool operator==(const JoystickMapping&) const = default;
};
inline void validate(const JoystickMapping& c) {
    if(c.game_response)validate(*c.game_response);
    constexpr double maximum=2000*std::numbers::pi/180;
    if(!std::isfinite(c.min_rad_s)||!std::isfinite(c.max_rad_s)||
       c.min_rad_s<0||c.max_rad_s<=c.min_rad_s||c.max_rad_s>maximum||
       !std::isfinite(c.inner_radius)||!std::isfinite(c.outer_radius)||
       c.inner_radius<0||c.inner_radius>=c.outer_radius||c.outer_radius>1)
        throw std::invalid_argument("invalid Gyro Joystick Mapping");
}
inline std::array<std::int32_t,2> stick(std::array<double,2> rate,const JoystickMapping& c) noexcept {
    if(c.game_response){const auto v=calibrated_stick(rate,*c.game_response);return {static_cast<std::int32_t>(std::lround(v[0]*32767)),static_cast<std::int32_t>(std::lround(v[1]*32767))};}
    const double speed=std::hypot(rate[0],rate[1]);
    if(speed<=c.min_rad_s)return {};
    const double u=std::clamp((speed-c.min_rad_s)/(c.max_rad_s-c.min_rad_s),0.0,1.0);
    const double radius=c.inner_radius+(c.outer_radius-c.inner_radius)*u;
    return {static_cast<std::int32_t>(std::lround(rate[0]/speed*radius*32767)),
            static_cast<std::int32_t>(std::lround(rate[1]/speed*radius*32767))};
}
}
