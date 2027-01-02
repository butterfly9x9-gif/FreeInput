#pragma once
#include "core/behavior/clock.h"
#include "core/geometry/vector.h"
#include <array>

namespace mapper::core::behavior {
// Signed increments in degrees. Filter time follows elapsed milliseconds,
// independent of report frequency, IMU batches and extra timer wakes.
class FollowRotation {
    static constexpr Time window=64;
    std::array<double,window> bins_{};
    Time tick_{},until_{};
    double sum_{};
public:
    Time remaining(Time now)const{
        return until_>now/ms?until_*ms-now:0;
    }
    double advance(Time now){
        double degrees=0;
        while(tick_<until_&&tick_<now/ms){
            degrees+=sum_/window;
            auto& old=bins_[++tick_%window];
            sum_-=old;
            old=0;
        }
        if(tick_==until_)sum_=0;
        return degrees;
    }
    // Advance to the sample time first. Large changes pass through on
    // this sample. Small changes use the same blend in both directions.
    double sample(Time now,double delta){
        const double direct=std::clamp((std::abs(delta)*geometry::rad-.02)/.02,0.,1.);
        const double slow=delta*(1-direct);
        if(slow){
            tick_=now/ms;
            until_=tick_+window;
            bins_[tick_%window]+=slow;
            sum_+=slow;
        }
        return delta*direct;
    }
};
}
