#pragma once
#include "timing/report_rate.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <optional>
#include <vector>

namespace mapper::output {
using CadenceDetector = timing::ReportRateDetector;

// A phase-locked grid. Waking late never redefines the period/phase. Skipped
// empty slots do not manufacture measurements or repeat relative movement.
class FixedTickClock {
public:
    void reset(std::uint64_t now,std::uint64_t period=2'000'000){period_=period;next_=now+period;}
    void set_period(std::uint64_t period){if(period)period_=period;}
    std::uint64_t period()const{return period_;}
    std::uint64_t deadline()const{return next_;}
    std::uint64_t at_or_after(std::uint64_t time)const{
        if(time<=next_)return next_;
        const auto delta=time-next_;
        return next_+(delta/period_+(delta%period_!=0))*period_;
    }
    std::uint64_t latest_due(std::uint64_t now)const{
        return now<next_?next_:next_+(now-next_)/period_*period_;
    }
    void advance(std::uint64_t now){if(now>=next_)next_+=((now-next_)/period_+1)*period_;}
private:
    std::uint64_t period_{2'000'000},next_{};
};
}
