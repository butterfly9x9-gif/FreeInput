#pragma once
#include "core/core.h"
#include "input/sample_timeline.h"
#include <functional>

namespace mapper::app {
// App composes Input sample preparation with Core. The mapping engine itself
// accepts values/times and has no source cadence estimator or batch queue.
class OrderedInputProcessor : public core::CoreProcessor {
    input::SensorSampleStream<core::SourceKey> sample_stream_;
    std::function<void(std::uint64_t,const input::UnifiedPhysicalInputFrame&,bool)> sample_observer_;
public:
    using core::CoreProcessor::CoreProcessor;
    void observe_prepared_samples(std::function<void(std::uint64_t,const input::UnifiedPhysicalInputFrame&,bool)> observer){sample_observer_=std::move(observer);}
    core::UnifiedOutputFrame process_ordered(const input::UnifiedPhysicalInputFrame&,std::uint64_t instance=0);
    core::UnifiedOutputFrame disconnect(const core::SourceKey& key) {sample_stream_.erase(key);return CoreProcessor::disconnect(key);}
    core::UnifiedOutputFrame reset() {sample_stream_.clear();return CoreProcessor::reset();}
    core::UnifiedOutputFrame shutdown() {sample_stream_.clear();return CoreProcessor::shutdown();}
};
using core::SourceKey;
using core::UnifiedOutputFrame;
inline core::UnifiedOutputFrame OrderedInputProcessor::process_ordered(const input::UnifiedPhysicalInputFrame& f, std::uint64_t instance) {
    if(stopped())throw std::logic_error("processor stopped");
    if(!core::valid_physical_frame(f))throw std::invalid_argument("invalid physical input frame");
    const SourceKey key{f.identity,instance};
    if(const auto* prior=input_state().find(key);prior && (f.sequence<=prior->current.sequence || f.timestamp_ns<prior->current.timestamp_ns))
        throw std::invalid_argument("source report order regression");
    const bool mapped=requires_sensor_samples();
    if(!mapped && !sample_observer_)return process(f,instance);
    auto reports=sample_stream_.ready_reports(f,key);
    // Monitoring observes the same prepared timeline, but must never delay
    // ordinary controls or emit additional mapping events merely to measure it.
    if(!mapped) {
        for(const auto& report:reports)for(const auto& part:sample_stream_.split_steps(report,key))sample_observer_(instance,part.frame,sample_stream_.confirmed(key));
        return process(f,instance);
    }
    if(reports.empty()){UnifiedOutputFrame pending;pending.valid=true;pending.deferred=true;return pending;}
    std::vector<UnifiedOutputFrame> outputs;
    for(const auto& report:reports){
        auto parts=sample_stream_.split_steps(report,key);
        if(parts.empty()){outputs.push_back(process(report,instance));continue;}
        if(!requires_sensor_samples(report,instance)) {
            if(sample_observer_)for(const auto& part:parts)
                sample_observer_(instance,part.frame,sample_stream_.confirmed(key));
            // Still consume this report's buttons, axes and relative deltas
            // once. Monitoring another sensor must not pace mapping output.
            outputs.push_back(process(report,instance));continue;
        }
        for(std::size_t i=0;i<parts.size();++i) {
            if(sample_observer_)sample_observer_(instance,parts[i].frame,sample_stream_.confirmed(key));
            auto output=process_prepared(parts[i].frame,instance,i!=0);
            output.ordered_sensor_step=true;
            const auto schedule=sample_stream_.delivery_time(parts[i].frame,key,parts.size()>1,parts[i].offset_ns);
            if(schedule)
                output.sensor_delivery_time=core::SensorDeliveryTime{schedule->stream,schedule->segment,schedule->sample_ns,schedule->interval_ns};
            if(output.sensor_delivery_time){
                auto& timing=*output.sensor_delivery_time;
                timing.batch_offset_ns=schedule->receipt_offset_ns?schedule->batch_offset_ns:
                    sample_stream_.startup_delay(key)+parts[i].offset_ns;
                // Startup can replay a buffered report using the current
                // callback's receipt token. Remove that already-elapsed wait.
                const auto buffered_age=f.timestamp_ns-report.timestamp_ns;
                timing.receipt_offset_ns=timing.batch_offset_ns>buffered_age?timing.batch_offset_ns-buffered_age:0;
                if(i>0&&outputs.back().sensor_delivery_time&&timing.sample_ns>outputs.back().sensor_delivery_time->sample_ns)
                    timing.interval_ns=timing.sample_ns-outputs.back().sensor_delivery_time->sample_ns;
            }
            for(auto& prefix:output.ordered_prefix)outputs.push_back(std::move(prefix));
            output.ordered_prefix.clear();outputs.push_back(std::move(output));
        }
    }
    auto final=std::move(outputs.back());outputs.pop_back();
    final.ordered_prefix=std::move(outputs);
    return final;
}

}
