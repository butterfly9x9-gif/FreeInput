#pragma once

#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>

namespace mapper::input {

// HID Sensor Page values are integers with an explicit SI Unit and exponent.
// The caller declares the scale (usually micro-units; DS4 uses 0.1 micro-unit).
// Both gyro (rad/s) and acceleration (m/s²) are SI. The original
// signed 16-bit device count is separately published on a vendor Usage; it
// must never be mislabeled as a standard calibrated sensor measurement.
inline std::optional<std::int64_t> hid_sensor_scaled_units(double si,double scale) noexcept {
    constexpr auto limit=static_cast<double>(std::numeric_limits<std::int32_t>::max());
    const double scaled=si*scale;
    if(!std::isfinite(scaled) || scaled < -limit || scaled > limit)return {};
    return static_cast<std::int64_t>(std::llround(scaled));
}
inline std::optional<std::int64_t> hid_sensor_micro_units(double si) noexcept {
    return hid_sensor_scaled_units(si,1'000'000.0);
}

} // namespace mapper::input
