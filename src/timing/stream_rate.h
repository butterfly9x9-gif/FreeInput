#pragma once
#include "timing/report_rate.h"
#include <cstdint>

namespace mapper::timing {
// Measures a prepared stream's own time axis, not packet arrivals, UI polling,
// changing values or a model-specific sample multiplier. The caller supplies
// the clock segment so a reconstruction change invalidates prior evidence.
class StreamRate {
    ReportRateDetector detector_{0,1};
    std::uint64_t segment_{},last_{};
    bool seen_{};
public:
    void observe(std::uint64_t time,std::uint64_t segment) {
        if(!seen_ || segment!=segment_ || time<last_) {
            detector_=ReportRateDetector{0,1};segment_=segment;seen_=true;
        } else if(time==last_)return;
        last_=time;detector_.observe(time);
    }
    std::uint64_t period()const{return detector_.report_period();}
    bool confirmed()const{return detector_.confirmed();}
};
}
