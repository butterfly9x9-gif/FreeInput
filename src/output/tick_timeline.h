#pragma once
#include "contracts/output_frame.h"
#include <algorithm>
#include <map>

namespace mapper::output {
// Admission-time translation from a source sample clock to the output clock.
// Worker wake-up times never shift this timeline. Each result keeps its time
// until its tick, even when three results arrive in one physical report.
class TickTimeline {
    struct State {std::uint64_t segment{},sample{},due{};};
    std::map<std::uint64_t,State> streams_;
public:
    void clear(){streams_.clear();}
    std::uint64_t due(const core::SensorDeliveryTime& sample,std::uint64_t receipt)const{
        const auto target=receipt+sample.receipt_offset_ns.value_or(sample.batch_offset_ns);
        const auto it=streams_.find(sample.stream);
        if(it==streams_.end() || it->second.segment!=sample.segment)return target;
        const auto& last=it->second;
        if(sample.sample_ns<last.sample || sample.sample_ns-last.sample>250'000'000)return target;
        const auto mapped=last.due+(sample.sample_ns-last.sample);
        // Re-anchor after a genuine interruption; never accumulate a permanent
        // queue delay. Ordinary receipt jitter does not redefine sample phase.
        const auto tolerance=std::max<std::uint64_t>(20'000'000,4*sample.interval_ns);
        const auto difference=mapped>target?mapped-target:target-mapped;
        return difference>tolerance?target:mapped;
    }
    void commit(const core::SensorDeliveryTime& sample,std::uint64_t due){
        streams_[sample.stream]={sample.segment,sample.sample_ns,due};
    }
};
}
