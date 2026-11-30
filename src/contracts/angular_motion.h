#pragma once
#include <array>
#include <cstdint>
namespace mapper::core::gyro_motion {
// One calibrated, shaped measurement before any Mouse or stick conversion.
// The sample identity and measurement interval travel with its angle delta.
struct AngularMotion2D {
    std::array<double,2> radians{};
    double interval_seconds{};
    std::uint64_t timestamp_ns{},clock_segment{},source_instance{},sequence{};
    std::array<std::uint16_t,7> source_id{}; // physical VID/PID/version/usage/interface/bus
    bool valid{};
    std::array<double,2> rate() const noexcept {
        return valid && interval_seconds>0 ?
            std::array<double,2>{radians[0]/interval_seconds,radians[1]/interval_seconds}:
            std::array<double,2>{};
    }
};
}
