#pragma once
#include "contracts/output_frame.h"
#include <algorithm>

namespace mapper::output {
// Bounded per-tick history covers 24 ksample/s at the provisional 500 Hz,
// including several target streams. This is output history, never an Input
// protocol limit. Digital transitions remain separate complete states.
inline constexpr std::size_t tick_history_limit=4096;
inline void compact_tick_events(std::vector<core::OutputEvent>& events){
    std::size_t count=0;
    for(const auto e:events){
        if(count && e.kind==core::EventKind::MouseMotion && events[count-1].kind==e.kind){
            events[count-1].x+=e.x;events[count-1].y+=e.y;
        }else events[count++]=e;
    }
    events.resize(count);
}
inline bool tick_mergeable(const core::UnifiedOutputFrame& a,const core::UnifiedOutputFrame& b) {
    if(a.digital_owners!=b.digital_owners || a.digital_ownership_valid!=b.digital_ownership_valid ||
       a.reset_digital_leases || b.reset_digital_leases || a.sensor_expiry_barrier || b.sensor_expiry_barrier ||
       a.reset_sensor_history_slots!=b.reset_sensor_history_slots || a.buttons!=b.buttons || a.hats!=b.hats ||
       a.axes.size()!=b.axes.size() || a.hid_fields.size()!=b.hid_fields.size() ||
       a.hid_sensor_samples.size()+b.hid_sensor_samples.size()>tick_history_limit ||
       a.quaternion_motion_samples.size()+b.quaternion_motion_samples.size()>tick_history_limit ||
       a.events.size()+b.events.size()>512)return false;
    const auto relative=[](const auto& e){return e.kind==core::EventKind::MouseMotion || e.kind==core::EventKind::MouseWheel;};
    if(!std::all_of(a.events.begin(),a.events.end(),relative)||!std::all_of(b.events.begin(),b.events.end(),relative))return false;
    for(std::size_t i=0;i<a.hid_fields.size();++i){const auto& x=a.hid_fields[i];const auto& y=b.hid_fields[i];
        if(x.target!=y.target || x.kind!=y.kind ||
           (x.target.field.usage_page==0x0d && x.target.field.usage==0x51 && x.value!=y.value) ||
           (x.kind!=core::HidOutputKind::Axis && x.kind!=core::HidOutputKind::Sensor && x.value!=y.value))return false;
    }
    return true;
}
inline core::UnifiedOutputFrame merge_tick(const core::UnifiedOutputFrame& a,const core::UnifiedOutputFrame& b){
    auto out=b;
    out.hid_sensor_samples.insert(out.hid_sensor_samples.begin(),a.hid_sensor_samples.begin(),a.hid_sensor_samples.end());
    out.quaternion_motion_samples.insert(out.quaternion_motion_samples.begin(),a.quaternion_motion_samples.begin(),a.quaternion_motion_samples.end());
    out.events=a.events;
    out.events.insert(out.events.end(),b.events.begin(),b.events.end());
    // Preserve wheel impulses and ordering. Mouse motion is additive;
    // quantization/remainders remain owned by the existing adapters.
    compact_tick_events(out.events);
    out.sensor_delivery_time.reset();out.ordered_sensor_step=false;
    return out;
}
}
