#pragma once
#include "input/input.h"
#include <limits>
#include <optional>

namespace mapper::input::protocols {
// Unwrapped device ticks, as in the old DSE decoder/SDL sensor clock. Retain
// fractional conversion across samples; host anchoring never changes this state.
class SensorMeasurementClock {
public:
    std::optional<SensorMeasurementTime> advance(std::uint64_t delta,bool reset,
                                                 std::uint64_t numerator,std::uint64_t denominator) {
        if(!numerator||!denominator)return std::nullopt;
        const auto limit=std::numeric_limits<std::uint64_t>::max()/numerator;
        if(!value_.segment||reset||ticks_>limit||delta>limit-ticks_) {
            if(value_.segment==std::numeric_limits<std::uint64_t>::max())return std::nullopt;
            ++value_.segment;ticks_=0;
        } else ticks_+=delta;
        value_.timestamp_ns=ticks_*numerator/denominator;return value_;
    }
    SensorMeasurementTime value() const noexcept { return value_; }
private:
    std::uint64_t ticks_{};SensorMeasurementTime value_{};
};
}
