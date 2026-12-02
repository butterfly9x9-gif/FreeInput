#pragma once
#include "contracts/output_frame.h"
#include <algorithm>
#include <map>
#include <limits>

namespace mapper::output {
// Only the Output executor advances this clock. A batch is replayed once at
// its represented sample cadence, not drained as a burst of native calls.
class SamplePacer {
    struct State {std::uint64_t segment{}, sample{}, deadline{}, actual{};};
    std::map<std::uint64_t,State> streams_;
public:
    void clear(){streams_.clear();}
    std::uint64_t deadline(const core::SensorDeliveryTime& sample,std::uint64_t now) const {
        const auto found=streams_.find(sample.stream);
        if(found==streams_.end() || found->second.segment!=sample.segment)return now;
        const auto& last=found->second;
        if(sample.sample_ns<last.sample || sample.sample_ns-last.sample>250'000'000)return now;
        const auto dt=sample.sample_ns>last.sample?sample.sample_ns-last.sample:sample.interval_ns;
        if(last.deadline>UINT64_MAX-dt || last.actual>UINT64_MAX-dt)return now;
        auto due=last.deadline+dt;
        // Normal wake-up jitter does not accumulate into clock drift. After
        // a substantial stall, re-anchor instead of dumping overdue samples.
        if(due<last.actual+dt/2)due=last.actual+dt;
        return due;
    }
    void commit(const core::SensorDeliveryTime& sample,std::uint64_t due,std::uint64_t actual){
        const auto previous=streams_.find(sample.stream);
        auto dt=sample.interval_ns;
        if(previous!=streams_.end()&&previous->second.segment==sample.segment&&sample.sample_ns>previous->second.sample)
            dt=sample.sample_ns-previous->second.sample;
        if(actual>due && actual-due>dt/2)due=actual;
        streams_[sample.stream]={sample.segment,sample.sample_ns,due,actual};
    }
};
} // namespace mapper::output
