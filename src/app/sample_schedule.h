#pragma once
#include "input/sample_timeline.h"
#include "contracts/output_frame.h"

namespace mapper::app {
// Both editor generations use the same startup-delay and receipt semantics.
template<class Key>
std::optional<core::SensorDeliveryTime> delivery_schedule(
    input::SensorSampleStream<Key>& stream,const Key& key,const input::PreparedInputStep& step,
    bool batch,std::uint64_t buffered_age,const std::optional<core::SensorDeliveryTime>& previous){
    auto s=stream.delivery_time(step.frame,key,batch,step.offset_ns);
    if(!s)return {};
    core::SensorDeliveryTime timing{s->stream,s->segment,s->sample_ns,s->interval_ns};
    timing.batch_offset_ns=s->receipt_offset_ns?s->batch_offset_ns:stream.startup_delay(key)+step.offset_ns;
    timing.receipt_offset_ns=timing.batch_offset_ns>buffered_age?timing.batch_offset_ns-buffered_age:0;
    if(previous&&timing.sample_ns>previous->sample_ns)
        timing.interval_ns=timing.sample_ns-previous->sample_ns;
    return timing;
}
}
