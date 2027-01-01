#pragma once
#include "core/behavior/clock.h"
#include <cmath>

namespace mapper::core::behavior {
// Duration belongs to the initial change in bearing. Its magnitude is taken
// before any output gain or calibration. Follow rotation has its own clock.
struct TurnTiming {
    static constexpr int max_ms=300;
    static constexpr double max_exponent=2;
    Time half_turn{100*ms};
    double exponent{};

    Time duration(double degrees)const{
        if(!half_turn||!degrees)return 0;
        if(!exponent)return half_turn;
        return Time(std::llround(half_turn*std::pow(std::abs(degrees)/180.,exponent)));
    }
};
}
