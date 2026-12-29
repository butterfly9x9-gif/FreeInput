#include <algorithm>
#include "core/raw_imu.h"
#include "core/core.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <numbers>
#include <set>
#include <stdexcept>
#include <tuple>
#include <type_traits>
#include <utility>

namespace mapper::core {

namespace {
bool same_source(const SourceKey& a, const SourceKey& b) noexcept { return !(a < b) && !(b < a); }
std::array<std::uint64_t,8> calibration_prefix(const SourceKey& key) noexcept {
    const auto& d=key.identity;
    return {d.vendor_id,d.product_id,d.version,d.usage_page,d.usage,
            d.interface_number,static_cast<std::uint64_t>(d.bus),key.instance};
}
gyro_calibration::Key calibration_key(const SourceKey& logical,const input::DeviceIdentity& physical,
                                      std::uint16_t collection,std::uint8_t report,
                                      std::uint16_t occurrence,bool legacy=false) noexcept {
    gyro_calibration::Key key{};
    const auto prefix=calibration_prefix(logical);
    std::copy(prefix.begin(),prefix.end(),key.parts.begin());
    key.parts[8]=physical.vendor_id;key.parts[9]=physical.product_id;
    key.parts[10]=physical.version;key.parts[11]=physical.usage_page;
    key.parts[12]=physical.usage;key.parts[13]=physical.interface_number;
    key.parts[14]=static_cast<std::uint64_t>(physical.bus);
    key.parts[15]=collection;key.parts[16]=report;
    key.parts[17]=occurrence;key.parts[18]=legacy;
    return key;
}
bool wins(const MappingContribution& a, const MappingContribution& b) noexcept {
    if (a.priority != b.priority) return a.priority > b.priority;
    if (a.binding != b.binding) return a.binding < b.binding;
    return a.source < b.source;
}
}

CoreProcessor::CoreProcessor(std::vector<ButtonEventBinding> bindings) : CoreProcessor([&] {
    // Existing entry points retain numbered pass-through using the same engine.
    BasicProfile profile;
    profile.numbered_passthrough = true;
    BindingId id = 1;
    for (const auto& b : bindings) {
        TargetKind kind;
        switch (b.output_kind) {
        case EventKind::Keyboard: kind = TargetKind::Keyboard; break;
        case EventKind::MouseButton: kind = TargetKind::MouseButton; break;
        case EventKind::Action: kind = TargetKind::Action; break;
        default: throw std::invalid_argument("button cannot target mouse motion");
        }
        profile.bindings.push_back({id++, {SourceKind::Button, b.source_button}, {kind, b.output_code}});
    }
    return profile;
}()) {}
CoreProcessor::CoreProcessor(BasicProfile profile) : CoreProcessor(compile_profile(std::move(profile))) {}
CoreProcessor::CoreProcessor(CompiledPlan plan) : plan_(std::move(plan)) {}
bool CoreProcessor::requires_sensor_samples(const input::UnifiedPhysicalInputFrame& f,std::uint64_t instance) const {
    if(!f.hid_description)return requires_sensor_samples();
    SourceState probe;probe.current.hid_description=f.hid_description;
    const auto fresh=[&](const HidFieldSelector& selector) {
        const auto index=probe.field_index(selector);
        return index && std::any_of(f.hid_report_fields.begin(),f.hid_report_fields.end(),
            [&](const auto& value){return value.valid && value.field_index==*index;});
    };
    const auto& p=plan_.configuration();
    for(const auto& config:p.quaternion_motions)if(fresh(config.gyro_field))return true;
    for(const auto& config:p.raw_imu)if(fresh(config.gyro_field))return true;
    const SourceKey incoming{f.identity,instance};
    for(const auto& b:p.bindings)if(b.enabled && b.source.matches(incoming) &&
        (b.source.kind==SourceKind::Gyro || b.source.kind==SourceKind::Sensor || b.target.kind==TargetKind::Sensor)) {
        if(!b.source.hid || fresh(*b.source.hid))return true;
    }
    return false;
}
UnifiedOutputFrame CoreProcessor::process(const input::UnifiedPhysicalInputFrame& f) { return process(f, 0); }
UnifiedOutputFrame CoreProcessor::process(const input::UnifiedPhysicalInputFrame& f, std::uint64_t instance) {
    return process_step(f,instance,false,false);
}
UnifiedOutputFrame CoreProcessor::process_step(const input::UnifiedPhysicalInputFrame& f, std::uint64_t instance,
                                              bool continuation, bool consumer_timing) {
    if (stopped_) throw std::logic_error("Core is shut down; reset before reuse");
    const auto& profile = plan_.configuration();
    // Preflight before servicing timers or updating physical state.
    if (!valid_physical_frame(f,consumer_timing)) throw std::invalid_argument("invalid physical input frame");
    const SourceKey incoming{f.identity,instance};
    // Different readers can deliver already-observed reports in a different
    // order. Keep each report's own Host timestamp, but never move the shared
    // mapping/deadline clock backwards. Per-source order is checked below.
    const auto event_time=std::max(logical_time_,f.timestamp_ns);
    const SourceState hid_probe{f,{}};
    if(profile.gyro_clutch && profile.gyro_clutch->source.matches(incoming) && profile.gyro_clutch->source.hid) {
        const auto index=hid_probe.field_index(*profile.gyro_clutch->source.hid);
        if(!index || f.hid_description->fields[*index].relative)
            throw std::invalid_argument("gyro clutch absolute input unavailable");
    }
    std::vector<BindingId> unavailable_bindings;
    for (const auto& b : profile.bindings) if (b.enabled && b.source.hid && b.source.matches(incoming)) {
        const auto index=hid_probe.field_index(*b.source.hid);
        if (!index) { unavailable_bindings.push_back(b.id); continue; }
        if(b.scalar_control)for(const auto& part:b.scalar_control->sources)
            if(part.source.hid&&!hid_probe.field_index(*part.source.hid))unavailable_bindings.push_back(b.id);
        if(b.stick_processing)for(const auto& part:b.stick_processing->sources)
            if(part.source.hid&&!hid_probe.field_index(*part.source.hid))unavailable_bindings.push_back(b.id);
        if(b.stick_processing&&b.stick_processing->other_axis.hid&&
           !hid_probe.field_index(*b.stick_processing->other_axis.hid))unavailable_bindings.push_back(b.id);
        if(b.button_behavior)for(const auto& member:b.button_behavior->chord)
            if(member.hid&&!hid_probe.field_index(*member.hid))unavailable_bindings.push_back(b.id);
        const bool relative=f.hid_description->fields[*index].relative;
        if (relative != b.hid_relative_motion.has_value())
            throw std::invalid_argument("HID relative/absolute binding mismatch");
    }
    if (!unavailable_bindings.empty()) {
        std::string detail="configured HID fields unavailable on source bindings=";
        for (const auto id:unavailable_bindings) {
            if (detail.back()!='=') detail+=',';
            detail+=std::to_string(id);
        }
        throw std::invalid_argument(detail);
    }
    if(f.hid_description) {
        std::optional<std::pair<std::uint16_t,std::uint8_t>> first_gyro;
        bool multiple_gyros{};
        for(const auto& field:f.hid_description->fields)
            if(field.usage_page==0x20 && field.usage==0x457) {
                const auto identity=std::pair(field.link_collection,field.report_id);
                if(!first_gyro)first_gyro=identity;
                else if(*first_gyro!=identity)multiple_gyros=true;
            }
        if(multiple_gyros)
            for(const auto& b:profile.bindings)
                if(b.enabled && b.source.kind==SourceKind::Gyro && !b.source.hid &&
                   b.source.matches(incoming))
                    throw std::invalid_argument("multiple HID gyros require an explicit field selector");
    }
    if (const auto* previous = state_.find({f.identity,instance}); !continuation && previous &&
        (f.sequence <= previous->current.sequence || f.timestamp_ns < previous->current.timestamp_ns))
        throw std::invalid_argument("source report order regression");
    const auto* prior = state_.find({f.identity,instance});
    for (const auto& b : profile.bindings) {
        const auto channel = b.source.channel;
        const bool rising = !b.source.hid && channel < f.buttons.size() && f.buttons[channel] &&
            (!prior || channel >= prior->current.buttons.size() || !prior->current.buttons[channel]);
        // A HID press can be discovered only after state_.update(). Reject a
        // deadline that cannot be represented before mutating that state.
        const bool possible_hid_press = b.source.hid &&
            hid_probe.field_index(*b.source.hid).has_value();
        if (b.enabled && b.condition.mode != TemporalMode::Direct &&
            (rising || possible_hid_press) &&
            b.source.matches({f.identity,instance}) &&
            b.condition.threshold_ns > std::numeric_limits<std::uint64_t>::max() - f.timestamp_ns)
            throw std::invalid_argument("temporal deadline overflow");
    }
    std::vector<OutputEvent> due_events;
    std::vector<UnifiedOutputFrame> due_states;
    // A late report must be classified against its own observation time
    // before a newer, unrelated source's high-water mark can expire its
    // press cycle. The external timer still services any remaining deadline.
    bool expired_during_input=false;
    std::vector<std::uint16_t> expired_slots;
    if (const auto due = next_deadline(); due && *due <= f.timestamp_ns) {
        auto due_frame=advance_time(event_time);
        due_states=std::move(due_frame.ordered_prefix);
        if(std::any_of(profile.bindings.begin(),profile.bindings.end(),[](const auto& b){return b.button_behavior.has_value() || b.condition.mode!=TemporalMode::Direct;})) {
            auto state=due_frame;state.events.clear();due_states.push_back(std::move(state));
        }
        due_events=std::move(due_frame.events);
        expired_during_input=due_frame.sensor_expiry_barrier;
        if(expired_during_input) expired_slots=std::move(due_frame.reset_sensor_history_slots);
    }
    auto& updated=state_.update({f.identity, instance}, f,continuation,consumer_timing);
    updated.consumer_sample_timing=consumer_timing;
    update_touch_actions(profile,updated,incoming);
    for(const auto& b:profile.bindings)if(b.enabled && !b.touch_action && b.source.kind==SourceKind::TouchClickRegion &&
        b.source.matches({f.identity,instance})){
        const auto click=updated.channel(b.source);
        if(!click.valid){
            // An absent item in its own report is unavailable, not a held
            // button. Other report IDs leave this button's state untouched.
            const auto index=updated.field_index(*b.source.hid);
            if(index && *index<updated.hid_updated_sequence.size() &&
               updated.hid_updated_sequence[*index]==f.sequence){
                updated.touch_click_held[b.id]=false;
                updated.touch_click_zone[b.id].reset();
            }
            continue;
        }
        const bool was_held=updated.touch_click_held[b.id];
        if(!click.held){updated.touch_click_held[b.id]=false;updated.touch_click_zone[b.id].reset();continue;}
        if(was_held)continue; // never reassign while the physical click is held
        updated.touch_click_held[b.id]=true;
        std::optional<std::tuple<std::uint64_t,std::uint64_t,TouchZone>> earliest;
        for(std::size_t slot=0;slot<f.touch.size();++slot){
            const auto& contact=f.touch[slot];
            if(!contact.active || !std::isfinite(contact.x) || contact.x<0 || contact.x>1)continue;
            const auto id=contact.has_contact_id ? (std::uint64_t(contact.contact_id)<<1)|1 : std::uint64_t(slot)<<1;
            const auto birth=updated.touch_birth.find(id);
            if(birth==updated.touch_birth.end())continue;
            const auto x=double(contact.x);
            const auto zone=x<1.0/3.0?TouchZone::Left:x<2.0/3.0?TouchZone::Middle:TouchZone::Right;
            const auto candidate=std::tuple{birth->second,id,zone};
            if(!earliest || std::get<0>(candidate)<std::get<0>(*earliest) ||
                (std::get<0>(candidate)==std::get<0>(*earliest) && std::get<1>(candidate)<std::get<1>(*earliest)))earliest=candidate;
        }
        updated.touch_click_zone[b.id]=earliest?std::optional(std::get<2>(*earliest)):std::nullopt;
    }
    const bool needs_gyro=diagnostic_quaternion_.has_value() || !profile.quaternion_motions.empty() ||
        std::any_of(profile.bindings.begin(),profile.bindings.end(),[&](const auto& b){
            return b.enabled && b.source.kind==SourceKind::Gyro && b.source.matches(incoming);
        });
    if(needs_gyro){
        auto readings=updated.sensor_readings(); // raw SI values before either Gyro mode
        bool switched{};
        bool invalid_rate{};
        if(!readings.empty()){
            std::map<gyro_calibration::Key,std::vector<std::size_t>> groups;
            std::vector<bool> keep(readings.size(),true);
            input::DeviceIdentity physical=f.identity;
            if(!f.sensor_samples.empty()){
                const auto& first=f.sensor_samples.front().source_identity;
                const bool one_physical=std::all_of(f.sensor_samples.begin(),f.sensor_samples.end(),
                    [&](const auto& sample){return same_source({sample.source_identity,0},{first,0});});
                if(one_physical)physical=first;
            }
            for(std::size_t i=0;i<readings.size();++i){
                const auto& r=readings[i];
                if(r.kind!=HidSensorReading::Kind::Gyro)continue;
                if(!std::all_of(r.present.begin(),r.present.end(),[](bool v){return v;})){
                    invalid_rate=true;keep[i]=false;continue;
                }
                groups[calibration_key(incoming,physical,r.collection_index,r.report_id,r.occurrence)].push_back(i);
            }
            for(auto& [key,indices]:groups){
                std::stable_sort(indices.begin(),indices.end(),[&](auto a,auto b){
                    return readings[a].sample_ordinal<readings[b].sample_ordinal;
                });
                for(std::size_t ordinal=0;ordinal<indices.size();++ordinal){
                    auto& r=readings[indices[ordinal]];
                    const auto measurement=(consumer_timing || r.timing==input::SensorTiming::DeviceClockAnchored)?
                        r.measurement_time:std::nullopt;
                    invalid_rate|=!std::all_of(r.si.begin(),r.si.end(),[](float v){return std::isfinite(v);});
                    const auto result=calibration_.consume(key,r.si,measurement,
                        r.source_arrival_timestamp_ns,indices.size(),ordinal);
                    switched|=result.bias_switched;
                    // The consumers rebase when bias changes. Do not replay
                    // earlier values from this batch under the new baseline.
                    if(result.bias_switched)for(std::size_t prior=0;prior<=ordinal;++prior)
                        keep[indices[prior]]=false;
                    if(result.corrected)r.si=*result.corrected;
                    else keep[indices[ordinal]]=false;
                }
            }
            for(std::size_t i=readings.size();i-->0;)if(!keep[i])readings.erase(readings.begin()+i);
            updated.calibrated_sensor_readings=std::move(readings);
        } else if(!updated.current.sensor_samples.empty()) {
            updated.calibrated_legacy_samples=updated.current.sensor_samples;
            auto& samples=*updated.calibrated_legacy_samples;
            std::map<gyro_calibration::Key,std::vector<std::size_t>> groups;
            for(std::size_t i=0;i<samples.size();++i)
                groups[calibration_key(incoming,samples[i].source_identity,UINT16_MAX,0,0,true)].push_back(i);
            std::vector<bool> keep(samples.size());
            for(auto& [key,indices]:groups)for(std::size_t ordinal=0;ordinal<indices.size();++ordinal){
                auto& sample=samples[indices[ordinal]];
                invalid_rate|=!std::all_of(sample.gyro.begin(),sample.gyro.end(),
                    [](float value){return std::isfinite(value);});
                const auto measurement=(consumer_timing || sample.timing==input::SensorTiming::DeviceClockAnchored)?
                    sample.measurement_time:std::nullopt;
                const auto result=calibration_.consume(key,sample.gyro,measurement,
                    sample.source_arrival_timestamp_ns,indices.size(),ordinal);
                switched|=result.bias_switched;
                if(result.bias_switched)for(std::size_t prior=0;prior<=ordinal;++prior)
                    keep[indices[prior]]=false;
                if(result.corrected){sample.gyro=*result.corrected;keep[indices[ordinal]]=true;}
            }
            for(std::size_t i=samples.size();i-->0;)if(!keep[i])samples.erase(samples.begin()+i);
        }
        if(switched || invalid_rate){
            gyro_.erase(incoming,!invalid_rate);quaternion_motion_.erase(incoming);
            std::erase_if(quaternion_axes_,[&](const auto& entry){
                return same_source(entry.first.first,incoming);});
            std::erase_if(quaternion_mouse_residual_,[&](const auto& entry){
                return same_source(entry.first.first,incoming);});
        }
    }
    sequence_ = f.sequence; timestamp_ = f.timestamp_ns;
    logical_time_ = event_time;
    // A different device can be delivered after a newer Host observation.
    // Deadlines are scheduled globally, but a new press/release belongs to
    // this source's own observed report time, not the global high-water mark.
    temporal_.update(profile,state_,{f.identity,instance},f.timestamp_ns);
    update_gyro_clutch(incoming);
    const bool allow_gyro=gyro_allowed(incoming);
    if(profile.gyro_clutch) {
        const auto c=updated.channel(profile.gyro_clutch->source);
        ++motion_diagnostics_.clutch_checks;
        motion_diagnostics_.clutch_invalid+=!c.valid;
        motion_diagnostics_.clutch_pressed+=c.valid&&c.held;
        motion_diagnostics_.clutch_blocked+=!allow_gyro;
    }
    gyro_.reconcile(profile,state_,temporal_);
    std::vector<quaternion_motion::Result> quaternion_samples;
    const auto motion = gyro_.consume(profile,{f.identity,instance},*state_.find({f.identity,instance}),temporal_,quaternion_samples);
    basic_motion_.reconcile(profile,state_,temporal_);
    const auto basic_motion=basic_motion_.consume(profile,{f.identity,instance},*state_.find({f.identity,instance}),temporal_);
    std::vector<MotionContribution> relative_motion;
    std::vector<HidOutputValue> out_relative_hid;
    for(const auto& b:profile.bindings) {
        if(!b.enabled || !b.hid_relative_motion || !b.source.matches(incoming))continue;
        const auto index=state_.find(incoming)->field_index(*b.source.hid);
        if(!index)continue; // preflight above guarantees the declaration
        const auto& config=*b.hid_relative_motion;
        for(const auto& field:f.hid_report_fields) if(field.field_index==*index && field.valid) {
            const double delta=double(field.logical_value)*config.counts_per_unit*config.sign;
            if(!std::isfinite(delta) || std::abs(delta)>1'000'000.0)
                throw std::invalid_argument("HID relative motion exceeds safe contribution");
            if(delta && b.target.hid_relative) {
                const auto value=std::llround(delta);
                if(value)out_relative_hid.push_back({*b.target.hid,HidOutputKind::RelativeAxis,
                    static_cast<std::int32_t>(value)});
            } else if(delta) relative_motion.push_back({incoming,b.id,config.vertical?0:delta,config.vertical?delta:0});
        }
    }

    std::vector<MotionContribution> quaternion_mouse;
    for(const auto& config:profile.quaternion_motions) {
        auto samples=quaternion_motion_.consume(config,incoming,*state_.find(incoming),false,quaternion_trace_enabled_);
        for(auto& sample:samples) {
            if(sample.gravity_ray_motion.valid) {
                ++motion_diagnostics_.aim_samples;
                const auto& before=sample.aim_filter_input;const auto& after=sample.aim_filter_output;
                motion_diagnostics_.filter_changed_samples+=std::hypot(before[0]-after[0],before[1]-after[1])>1e-9;
                const auto shaped=sample.gravity_ray_motion.rate();
                motion_diagnostics_.shaping_changed_samples+=std::hypot(shaped[0]-after[0],shaped[1]-after[1])>1e-9;
            }
            if(config.laser_pointer && config.laser_pointer->target==quaternion_motion::Config::LaserConfig::Target::Mouse) {
                const auto factor=config.laser_pointer->gravity_ray_mouse
                    ? gyro_motion::counts_per_radian({config.mouse_mapping->game_counts_per_360,1})
                    : gyro_motion::counts_per_radian(*config.mouse_mapping);
                auto& residual=quaternion_mouse_residual_[{incoming,config.id}];
                residual[0]+=(config.laser_pointer->gravity_ray_mouse?
                    sample.gravity_ray_motion.radians[0]:sample.laser.mouse_dx)*factor;
                residual[1]+=(config.laser_pointer->gravity_ray_mouse?
                    sample.gravity_ray_motion.radians[1]:sample.laser.dy)*factor;
                const double x=std::trunc(residual[0]),y=std::trunc(residual[1]);
                residual[0]-=x;residual[1]-=y;
                if(x||y)quaternion_mouse.push_back({incoming,config.id,x,y});
            } else if(config.mouse_mapping) {
                const auto factor=gyro_motion::counts_per_radian(*config.mouse_mapping);
                auto& residual=quaternion_mouse_residual_[{incoming,config.id}];
                residual[0]+=sample.direction_delta.horizontal*factor;
                residual[1]+=sample.direction_delta.vertical*factor;
                const double x=std::trunc(residual[0]),y=std::trunc(residual[1]);
                residual[0]-=x;residual[1]-=y;
                if(x||y)quaternion_mouse.push_back({incoming,config.id,x,y});
            } else if(config.mouse_counts_per_radian) {
                const auto x=sample.direction_delta.horizontal*config.mouse_counts_per_radian;
                const auto y=sample.direction_delta.vertical*config.mouse_counts_per_radian;
                if(x||y)quaternion_mouse.push_back({incoming,config.id,x,y});
            }
            if(config.laser_pointer && config.joystick_mapping) {
                const auto rate=config.laser_pointer->gravity_ray_mouse?
                    sample.gravity_ray_motion.rate():sample.interval_seconds>0?
                    std::array<double,2>{sample.laser.dx/sample.interval_seconds,
                                         (sample.has_filtered_chart?sample.filtered_chart_vertical:sample.laser.dy)/sample.interval_seconds}:
                    std::array<double,2>{};
                auto& state=quaternion_axes_[{incoming,config.id}];
                state.x={TargetKind::Axis,config.joystick_x,config.joystick_x_hid};
                state.y={TargetKind::Axis,config.joystick_y,config.joystick_y_hid};
                state.value=gyro_motion::stick(rate,*config.joystick_mapping);
            } else if(config.joystick_mapping){
                const auto rate=sample.interval_seconds>0?
                    std::array<double,2>{sample.direction_delta.horizontal/sample.interval_seconds,
                                         sample.direction_delta.vertical/sample.interval_seconds}:
                    std::array<double,2>{};
                auto& state=quaternion_axes_[{incoming,config.id}];
                state.x={TargetKind::Axis,config.joystick_x,config.joystick_x_hid};
                state.y={TargetKind::Axis,config.joystick_y,config.joystick_y_hid};
                state.value=gyro_motion::stick(rate,*config.joystick_mapping);
            }
            quaternion_samples.push_back(std::move(sample));
        }
    }
    if(diagnostic_quaternion_) {
        auto samples=quaternion_motion_.consume(*diagnostic_quaternion_,incoming,*state_.find(incoming),true);
        quaternion_samples.insert(quaternion_samples.end(),
            std::make_move_iterator(samples.begin()),std::make_move_iterator(samples.end()));
    }
    const auto attitude_sample_count=quaternion_samples.size();
    for(const auto& raw:profile.raw_imu) {
        auto samples=raw_imu_samples(raw,incoming,*state_.find(incoming));
        quaternion_samples.insert(quaternion_samples.end(),samples.begin(),samples.end());
    }
    if(!gyro_allowed(incoming))for(auto& sample:quaternion_samples) {
        sample.imu.gyro_rad_s={};
        const auto previous=virtual_imu_.find({incoming,sample.motion_id});
        if(previous!=virtual_imu_.end())sample.imu.accel_m_s2={previous->second.accel[0]/1e6,previous->second.accel[1]/1e6,previous->second.accel[2]/1e6};
    }
    for(const auto& sample:quaternion_samples) {
        if(!sample.has_imu)continue;
        const auto config=profile.compiled_imu.find(sample.motion_id);
        if(config==profile.compiled_imu.end())continue;
        auto& held=virtual_imu_[{incoming,sample.motion_id}];
        held.targets=config->second;
        const std::array<quaternion_motion::Vec3,2> vectors{sample.imu.accel_m_s2,sample.imu.gyro_rad_s};
        for(unsigned group=0;group<2;++group)for(unsigned axis=0;axis<3;++axis) {
            const auto v=axis==0?vectors[group].x:axis==1?vectors[group].y:vectors[group].z;
            const auto micro=std::round(v*1'000'000.0);
            if(!std::isfinite(micro) || micro<INT32_MIN || micro>INT32_MAX)
                throw std::invalid_argument("Virtual IMU component outside micro-SI output range");
            (group==0?held.accel:held.gyro)[axis]=static_cast<std::int32_t>(micro);
        }
        const auto arrival=sample.host_arrival_ns?sample.host_arrival_ns:f.timestamp_ns;
        if(held.arrival_ns && arrival>held.arrival_ns && arrival-held.arrival_ns<100'000'000) {
            held.intervals_ns[held.interval_next++%held.intervals_ns.size()]=arrival-held.arrival_ns;
            held.interval_count=std::min<unsigned>(held.interval_count+1,held.intervals_ns.size());
        }
        held.arrival_ns=arrival;
        // Five missed source periods, bounded to 5..25 ms. DSE USB's measured
        // ~1 ms cadence therefore expires at 5 ms; slower sources adapt.
        std::uint64_t freshness_ns=5'000'000;
        if(held.interval_count>=4) {
            auto periods=held.intervals_ns;
            std::sort(periods.begin(),periods.begin()+held.interval_count);
            freshness_ns=std::clamp(periods[held.interval_count/2]*5,
                std::uint64_t{5'000'000},std::uint64_t{25'000'000});
        }
        held.deadline_ns=held.arrival_ns>UINT64_MAX-freshness_ns?UINT64_MAX:
            held.arrival_ns+freshness_ns;
        held.source_sequence=sample.source_report_sequence;
        held.expired=false;
    }
    auto out = publish();
    out.sensor_expiry_barrier=expired_during_input;
    for(const auto slot:expired_slots)
        if(std::find(out.reset_sensor_history_slots.begin(),out.reset_sensor_history_slots.end(),slot)==out.reset_sensor_history_slots.end())
            out.reset_sensor_history_slots.push_back(slot);
    auto record_gyro=[&](const auto& contributions) {
        for(const auto& c:contributions)
            (allow_gyro?motion_diagnostics_.gyro_mouse_counts:motion_diagnostics_.blocked_gyro_mouse_counts)+=std::abs(c.x)+std::abs(c.y);
    };
    record_gyro(quaternion_mouse);record_gyro(motion);
    for(const auto& c:basic_motion)if(std::any_of(profile.bindings.begin(),profile.bindings.end(),[&](const auto& b){return b.id==c.binding&&b.flick.has_value();}))
        motion_diagnostics_.flick_mouse_counts+=std::abs(c.x)+std::abs(c.y);
    if(allow_gyro)composer_.append_motion(out,quaternion_mouse);
    out.quaternion_motion_samples=std::move(quaternion_samples);
    for(const auto& sample:out.quaternion_motion_samples) {
        const auto config=profile.compiled_imu.find(sample.motion_id);
        if(config==profile.compiled_imu.end() || !sample.has_imu)continue;
        const std::array<quaternion_motion::Vec3,2> vectors{sample.imu.accel_m_s2,sample.imu.gyro_rad_s};
        const std::array<HidOutputSelector,2> targets{config->second.accel_x,config->second.gyro_x};
        for(unsigned group=0;group<2;++group) {
            const std::array<double,3> axes{vectors[group].x,vectors[group].y,vectors[group].z};
            for(unsigned axis=0;axis<3;++axis) {
                const double micro=std::round(axes[axis]*1'000'000.0);
                if(!std::isfinite(micro) || micro<INT32_MIN || micro>INT32_MAX)
                    throw std::invalid_argument("Virtual IMU component outside micro-SI output range");
                auto target=targets[group];target.field.usage=static_cast<std::uint16_t>(target.field.usage+axis);
                const auto value=static_cast<std::int32_t>(micro);
                const auto held=std::find_if(out.hid_fields.begin(),out.hid_fields.end(),
                    [&](const auto& f){return f.target==target && f.kind==HidOutputKind::Sensor;});
                if(held==out.hid_fields.end())throw std::logic_error("Virtual IMU target was not compiled");
                held->value=value;
                HidOutputSensorSample timed{};timed.target=target;timed.micro_si=value;
                if(sample.aim_matched_imu) {
                    timed.matched_si=axes[axis];
                    timed.matched_interval=sample.interval_seconds;
                    timed.motion_id=sample.motion_id;
                    timed.trajectory_segment=sample.trajectory_segment;
                }
                timed.timestamp_ns=sample.timestamp_ns;timed.host_arrival_ns=sample.host_arrival_ns;
                if(sample.time_basis==quaternion_motion::TimeBasis::DeviceMeasurement)
                    timed.measurement_time={{sample.clock_segment,sample.timestamp_ns}};
                timed.source_id=sample.source_id;timed.source_instance=sample.source_instance;
                timed.source_report_sequence=sample.source_report_sequence;
                timed.sample_ordinal=sample.sample_ordinal;
                timed.time_basis=sample.time_basis==quaternion_motion::TimeBasis::DeviceMeasurement?
                    OutputSampleTimeBasis::DeviceClock:OutputSampleTimeBasis::Estimated;
                out.hid_sensor_samples.push_back(std::move(timed));
            }
        }
    }
    // Raw transport shares SI publication/freshness handling above, but is not
    // an integrated attitude trajectory. Only real attitude results belong in
    // quaternion diagnostics; raw measurements remain in hid_sensor_samples.
    out.quaternion_motion_samples.resize(attitude_sample_count);
    // Preserve freshly mapped physical sensor samples alongside the held
    // target field values. A publish() from a timer, reload or disconnect
    // has no new measurements and must never replay this history.
    std::map<HidOutputSelector,MappingContribution> sensor_winners;
    for(const auto& [key,source]:state_.sources()) for(const auto& b:profile.bindings) {
        if(!b.enabled || b.source.kind!=SourceKind::Sensor || !b.source.hid ||
           b.target.kind!=TargetKind::Sensor || !b.target.hid ||
           b.condition.mode!=TemporalMode::Direct || !b.source.matches(key) ||
           !temporal_.allows(b,key,source)) continue;
        const auto channel=source.channel(b.source);
        if(!channel.valid)continue;
        MappingContribution c{key,b.id,b.target,channel.value,b.priority};
        const auto it=sensor_winners.find(*b.target.hid);
        if(it==sensor_winners.end() || wins(c,it->second))
            sensor_winners.insert_or_assign(*b.target.hid,c);
    }
    const auto& fresh=*state_.find(incoming);
    const auto readings=sensor_winners.empty()?std::vector<HidSensorReading>{}:fresh.sensor_readings();
    for(const auto& [target,winner]:sensor_winners) {
        if(!same_source(winner.source,incoming))continue;
        const auto binding=std::find_if(profile.bindings.begin(),profile.bindings.end(),
            [&](const auto& b){return b.id==winner.binding;});
        if(binding==profile.bindings.end())continue;
        const auto index=fresh.field_index(*binding->source.hid);
        if(!index)continue;
        const auto& field=fresh.current.hid_description->fields[*index];
        const bool gyro=field.usage>=0x457 && field.usage<=0x459;
        const auto axis=unsigned(field.usage-(gyro?0x457:0x453));
        for(const auto& reading:readings) {
            if(reading.kind!=(gyro?HidSensorReading::Kind::Gyro:HidSensorReading::Kind::Accel) ||
               reading.collection_index!=field.link_collection || reading.report_id!=field.report_id ||
               !reading.present[axis])continue;
            const double micro=std::round(double(reading.si[axis])*1'000'000.0);
            if(!std::isfinite(micro) || micro<INT32_MIN || micro>INT32_MAX)continue;
            const auto& id=incoming.identity;
            HidOutputSensorSample sample{};
            sample.target=target;sample.micro_si=static_cast<std::int32_t>(micro);
            sample.timestamp_ns=consumer_timing && reading.measurement_time?reading.measurement_time->timestamp_ns:reading.timestamp_ns;
            sample.host_arrival_ns=reading.source_arrival_timestamp_ns;
            if(reading.measurement_time)
                sample.measurement_time={{reading.measurement_time->segment,reading.measurement_time->timestamp_ns}};
            sample.source_id={id.vendor_id,id.product_id,id.version,id.usage_page,id.usage,
                              id.interface_number,static_cast<std::uint16_t>(id.bus)};
            sample.source_instance=incoming.instance;sample.source_report_sequence=f.sequence;
            sample.sample_ordinal=reading.sample_ordinal;
            sample.time_basis=reading.timing==input::SensorTiming::DeviceClockAnchored
                ? OutputSampleTimeBasis::DeviceClock :
                reading.timing==input::SensorTiming::ArrivalEstimated
                ? OutputSampleTimeBasis::Estimated:OutputSampleTimeBasis::HostArrival;
            out.hid_sensor_samples.push_back(std::move(sample));
        }
    }
    std::stable_sort(out.hid_sensor_samples.begin(),out.hid_sensor_samples.end(),
        [](const auto& a,const auto& b){return std::tie(a.timestamp_ns,a.sample_ordinal,a.target)<
                                             std::tie(b.timestamp_ns,b.sample_ordinal,b.target);});
    for(const auto& field:out_relative_hid) {
        const auto it=std::find_if(out.hid_fields.begin(),out.hid_fields.end(),[&](const auto& prior){
            return prior.target==field.target && prior.kind==field.kind;});
        if(it==out.hid_fields.end())out.hid_fields.push_back(field);
        else it->value=static_cast<std::int32_t>(std::clamp<std::int64_t>(
            std::int64_t(it->value)+field.value,INT32_MIN,INT32_MAX));
    }
    if(gyro_allowed(incoming))composer_.append_motion(out,motion);
    composer_.append_motion(out,basic_motion);
    composer_.append_motion(out,relative_motion);
    for(const auto& b:profile.bindings)if(b.enabled&&b.touch_action&&b.source.matches(incoming)&&b.target.kind==TargetKind::MouseMotion){
        auto& held=updated.touch_actions[b.id];held.residual+=held.value;
        const auto delta=std::trunc(held.residual);held.residual-=delta;held.value=0;
        if(delta!=0)out.events.push_back({EventKind::MouseMotion,0,false,
            float(b.touch_action->mode==TouchActionConfig::Mode::MouseY?0:delta),
            float(b.touch_action->mode==TouchActionConfig::Mode::MouseY?delta:0)});
    }
    out.events.insert(out.events.begin(),due_events.begin(),due_events.end());
    out.ordered_prefix=std::move(due_states);
    return out;
}
void CoreProcessor::describe_digital_owners(UnifiedOutputFrame& out,const std::vector<MappingContribution>& contributions) {
    out.digital_ownership_valid=true;
    struct Decision {SourceKey source;SourceReference control;unsigned kind;std::uint64_t token;};
    std::vector<Decision> decisions;
    std::set<std::tuple<SourceKey,BindingId,std::uint64_t>> live;
    for(const auto& [key,source]:state_.sources())for(const auto& b:plan_.configuration().bindings) {
        if(!b.enabled||!b.source.matches(key))continue;
        // Describe physical owners even when the current Profile has no pulse
        // subscribers. A Profile switch must not let a prior lease target mask
        // a new ordinary binding that now owns that same target.
        if(b.source.kind==SourceKind::Button&&!source.channel(b.source).valid)continue;
        if(b.target.kind!=TargetKind::Button&&b.target.kind!=TargetKind::Keyboard&&b.target.kind!=TargetKind::MouseButton&&!b.target.hat_mask)continue;
        const auto owner_key=std::make_tuple(key,b.id,std::uint64_t{});live.insert(owner_key);
        auto& owner=delivery_owners_[owner_key];if(!owner.owner)owner.owner=next_delivery_token_++;
        const auto contribution=std::find_if(contributions.begin(),contributions.end(),[&](const auto& c){return c.binding==b.id && !(c.source<key)&&!(key<c.source);});
        const bool down=contribution!=contributions.end()&&contribution->value!=0;
        const bool pulse=down&&(temporal_.synthetic(b.id,key)||b.condition.mode==TemporalMode::Tap||(b.gyro&&b.gyro->posture&&!b.gyro->posture->hold));
        const auto generation=b.gyro&&b.gyro->posture?gyro_.posture_generation(key,b.id):temporal_.generation(b.id,key);
        const bool posture_pulse=b.gyro && b.gyro->posture && !b.gyro->posture->hold;
        if(posture_pulse && !generation)owner.generation=0; // reference reset
        if(pulse&&(owner.generation!=generation || (!posture_pulse && !owner.pulse))){
            owner.action=next_delivery_token_++;owner.gesture=owner.action;owner.generation=generation;
        }
        if(pulse){
            const auto action=b.button_behavior?b.button_behavior->action:button_behavior::Action::Tap;
            const unsigned kind=b.gyro&&b.gyro->posture?3+b.gyro->posture->direction:
                action==button_behavior::Action::Double?1:action==button_behavior::Action::Release?2:0;
            const auto existing=std::find_if(decisions.begin(),decisions.end(),[&](const auto& d){
                return !(d.source<key)&&!(key<d.source)&&d.kind==kind&&d.control.kind==b.source.kind&&
                    d.control.hat_mask==b.source.hat_mask&&d.control.hid==b.source.hid&&(b.source.hid||d.control.channel==b.source.channel);
            });
            if(existing==decisions.end())decisions.push_back({key,b.source,kind,owner.gesture});
            else owner.gesture=existing->token;
        }
        owner.pulse=pulse;
        DigitalDeliveryTarget target;
        target.kind=b.target.kind==TargetKind::Button?DigitalDeliveryTarget::Kind::Button:
            b.target.kind==TargetKind::Keyboard?DigitalDeliveryTarget::Kind::Keyboard:
            b.target.kind==TargetKind::Hat?DigitalDeliveryTarget::Kind::Hat:DigitalDeliveryTarget::Kind::MouseButton;
        target.channel=b.target.hid?0:b.target.channel;target.hid=b.target.hid;target.hat_mask=b.target.hat_mask;
        out.digital_owners.push_back({owner.owner,pulse?owner.action:0,std::move(target),down&&!pulse,pulse?owner.gesture:0});
    }
    // Legacy numbered pass-through is another physical owner, not a synthetic
    // action. Preserve it when an advanced binding shares the same target.
    for(const auto& c:contributions) {
        if(c.binding || c.target.kind!=TargetKind::Button || c.target.hid)continue;
        const auto key=std::make_tuple(c.source,BindingId{},std::uint64_t(c.target.channel));live.insert(key);
        auto& owner=delivery_owners_[key];if(!owner.owner)owner.owner=next_delivery_token_++;
        out.digital_owners.push_back({owner.owner,0,{DigitalDeliveryTarget::Kind::Button,c.target.channel,{}},c.value!=0});
    }
    // Whole-hat mappings and numbered passthrough retain each physical bit.
    for(const auto& c:contributions) if(c.target.kind==TargetKind::Hat&&!c.target.hat_mask) {
        const bool superseded=std::any_of(contributions.begin(),contributions.end(),[&](const auto& other){
            if(other.target.kind!=TargetKind::Hat||other.target.hat_mask||other.target.hid!=c.target.hid||(!c.target.hid&&other.target.channel!=c.target.channel))return false;
            if(other.priority!=c.priority)return other.priority>c.priority;
            if(other.binding!=c.binding)return other.binding<c.binding;
            return other.source<c.source;
        });
        if(superseded)continue;
        for(std::uint8_t mask:{1,2,4,8}) {
            const auto key=std::make_tuple(c.source,c.binding,(std::uint64_t{1}<<63)|(std::uint64_t(c.target.channel)<<8)|mask);live.insert(key);
            auto& owner=delivery_owners_[key];if(!owner.owner)owner.owner=next_delivery_token_++;
            DigitalDeliveryTarget target{DigitalDeliveryTarget::Kind::Hat,c.target.hid?0:c.target.channel,c.target.hid,mask};
            out.digital_owners.push_back({owner.owner,0,target,(c.value&mask)!=0});
        }
    }
    std::erase_if(delivery_owners_,[&](const auto& item){return !live.contains(item.first);});
}
bool CoreProcessor::gyro_allowed(const SourceKey& key) const {
    const auto& config=plan_.configuration().gyro_clutch;if(!config)return true;
    const auto it=gyro_clutch_.find(key);
    return config->source.matches(key)&&it!=gyro_clutch_.end()&&it->second.allows(config->settings);
}
void CoreProcessor::update_gyro_clutch(const SourceKey& key) {
    const auto& config=plan_.configuration().gyro_clutch;if(!config)return;
    const auto* source=state_.find(key);if(!source)return;
    const auto c=source->channel(config->source);
    double value=c.held?1:0;
    if(config->source.kind==SourceKind::Axis) {
        value=config->settings.unipolar?(double(c.value)+32768)/65535.0:
            double(c.value)/(c.value<0?32768.0:32767.0)*config->settings.direction;
    }
    gyro_clutch_[key].update(config->settings,c.valid&&config->source.matches(key),value);
}
UnifiedOutputFrame CoreProcessor::publish() {
    const auto& profile = plan_.configuration();
    gyro_.reconcile(profile,state_,temporal_);
    basic_motion_.reconcile(profile,state_,temporal_);
    auto basic_contributions = BasicMapping::evaluate(profile, state_, &temporal_);
    const auto camera_motion=camera_actions_.consume(profile,state_,basic_contributions,logical_time_);
    auto contributions = basic_contributions;
    auto gyro_axes=gyro_.axis_contributions(profile);
    std::erase_if(gyro_axes,[&](const auto& c){return !gyro_allowed(c.source);});
    contributions.insert(contributions.end(),gyro_axes.begin(),gyro_axes.end());
    for(const auto& [key,axis]:quaternion_axes_) {
        if(!gyro_allowed(key.first))continue;
        if(std::none_of(profile.quaternion_motions.begin(),profile.quaternion_motions.end(),
            [&](const auto& c){return c.id==key.second&&(c.joystick_mapping.has_value() ||
                (c.laser_pointer && c.laser_pointer->target==quaternion_motion::Config::LaserConfig::Target::Joystick));}))continue;
        contributions.push_back({key.first,key.second,axis.x,axis.value[0],0});
        contributions.push_back({key.first,key.second,axis.y,axis.value[1],0});
    }
    // Hold the last genuine virtual measurement across unrelated input frames.
    // A timed expiry changes only Gyro; Accel retains its last specific force.
    const auto apply_imu=[&](UnifiedOutputFrame& frame){
     struct Selected {bool fresh{};std::uint64_t arrival{};std::int32_t value{};};
     std::map<HidOutputSelector,Selected> selected;
     for(const auto& [key,held]:virtual_imu_)for(unsigned group=0;group<2;++group)
        for(unsigned axis=0;axis<3;++axis) {
            auto target=group==0?held.targets.accel_x:held.targets.gyro_x;
            target.field.usage=static_cast<std::uint16_t>(target.field.usage+axis);
            const bool fresh=!held.expired&&gyro_allowed(key.first);
            auto found=selected.find(target);
            if(found==selected.end() || (fresh && !found->second.fresh) ||
               (fresh==found->second.fresh && held.arrival_ns>=found->second.arrival))
                selected[target]={fresh,held.arrival_ns,
                    group==0?held.accel[axis]:!fresh?0:held.gyro[axis]};
        }
     for(const auto& [id,imu]:profile.compiled_imu) {
         const auto& target=imu.gyro_x;
         const auto owner=selected.find(target);
         if(owner==selected.end() || !owner->second.fresh)
             frame.reset_sensor_history_slots.push_back(target.slot);
     }
     for(const auto& [target,value]:selected) {
            const auto it=std::find_if(frame.hid_fields.begin(),frame.hid_fields.end(),
                [&](const auto& field){return field.target==target && field.kind==HidOutputKind::Sensor;});
            if(it!=frame.hid_fields.end())it->value=value.value;
     }
    };
    auto out = composer_.compose(profile, contributions, sequence_, timestamp_);
    composer_.append_motion(out,camera_motion);
    // Quaternion motion IDs belong to a different namespace from binding IDs.
    // Only ordinary mapping contributions can own digital buttons/hat bits;
    // mixing gyro axes here can turn a matching motion ID into a held button.
    auto digital_contributions=basic_contributions;
    for(const auto& c:gyro_axes)if(const auto index=plan_.binding_index(c.binding);index && profile.bindings[*index].gyro->posture)digital_contributions.push_back(c);
    describe_digital_owners(out,digital_contributions);
    apply_imu(out);
    if (temporal_.has_pulses()) {
        temporal_.finish_pulses();
        auto sustained = BasicMapping::evaluate(profile,state_,&temporal_);
        camera_actions_.consume(profile,state_,sustained,logical_time_);
        sustained.insert(sustained.end(),gyro_axes.begin(),gyro_axes.end());
        for(const auto& [key,axis]:quaternion_axes_) {
        if(!gyro_allowed(key.first))continue;
            if(std::any_of(profile.quaternion_motions.begin(),profile.quaternion_motions.end(),
                [&](const auto& c){return c.id==key.second && (c.joystick_mapping ||
                    (c.laser_pointer && c.laser_pointer->target==quaternion_motion::Config::LaserConfig::Target::Joystick));})) {
                sustained.push_back({key.first,key.second,axis.x,axis.value[0],0});
                sustained.push_back({key.first,key.second,axis.y,axis.value[1],0});
            }
        }
        auto settled = composer_.compose(profile,sustained,sequence_,timestamp_);
        apply_imu(settled);
        settled.events.insert(settled.events.begin(),out.events.begin(),out.events.end());
        settled.digital_ownership_valid=out.digital_ownership_valid;
        settled.digital_owners=std::move(out.digital_owners);
        return settled;
    }
    return out;
}
UnifiedOutputFrame CoreProcessor::disconnect(const SourceKey& key) {

    // Callers may pass a key borrowed from InputState; erasing it invalidates that reference.
    const SourceKey owned=key;
    gyro_clutch_.erase(owned);
    state_.erase(owned); temporal_.erase(owned); gyro_.erase(owned); basic_motion_.erase(owned); camera_actions_.erase(owned);
    quaternion_motion_.erase(owned);
    std::erase_if(virtual_imu_,[&](const auto& entry){return same_source(entry.first.first,owned);});
    calibration_.erase_prefix(calibration_prefix(owned));
    std::erase_if(quaternion_axes_,[&](const auto& entry){return !(entry.first.first<owned)&&!(owned<entry.first.first);});
    std::erase_if(quaternion_mouse_residual_,[&](const auto& entry){return !(entry.first.first<owned)&&!(owned<entry.first.first);});
    return publish();
}
UnifiedOutputFrame CoreProcessor::set_binding_enabled(BindingId id, bool enabled) {
    const auto index = plan_.binding_index(id);
    if (!index) throw std::invalid_argument("unknown binding id");
    auto configuration=plan_.configuration();
    configuration.bindings[*index].enabled=enabled;
    auto candidate=compile_profile(std::move(configuration));
    // A gesture's available actions participate in arbitration. Rebuild the
    // contract on either enable or disable; stale flags must not consume a
    // single click for an action which is no longer enabled.
    if(plan_.configuration().bindings[*index].button_behavior)
        return replace_profile(std::move(candidate));
    plan_.swap(candidate);
    if (!enabled) temporal_.disable(id);
    return publish();
}
UnifiedOutputFrame CoreProcessor::replace_profile(BasicProfile profile) {
    return replace_profile(compile_profile(std::move(profile)));
}
UnifiedOutputFrame CoreProcessor::replace_profile(CompiledPlan plan) {
    // All allocations/evaluation occur on a candidate. Any failure leaves
    // installed configuration, deadlines, sensor history and outputs intact.
    CoreProcessor candidate(std::move(plan));
    candidate.state_ = state_;
    candidate.state_.clear_touch_actions();
    candidate.calibration_ = calibration_; // Retain live source/IMU bias across an atomic Profile edit.
    candidate.composer_ = composer_;
    candidate.sequence_ = sequence_; candidate.timestamp_ = timestamp_;
    candidate.logical_time_ = logical_time_; candidate.stopped_ = stopped_;
    candidate.temporal_.rebuild(candidate.plan_.configuration(),candidate.state_,logical_time_);
    // Retain Simple Gyro integration only when its producer contracts are
    // unchanged. Quaternion-only edits must not rebase a live Simple stream.
    const auto same_key=[](const SourceKey& a,const SourceKey& b){return !(a<b)&&!(b<a);};
    const auto same_identity=[&](const input::DeviceIdentity& a,const input::DeviceIdentity& b){
        return same_key({a,0},{b,0});};
    const auto same_source=[&](const SourceReference& a,const SourceReference& b){
        return a.kind==b.kind && a.channel==b.channel && a.hat_mask==b.hat_mask &&
            a.instance==b.instance &&
            a.hid==b.hid && bool(a.device)==bool(b.device) &&
            (!a.device || same_key(*a.device,*b.device)) && bool(a.identity)==bool(b.identity) &&
            (!a.identity || same_identity(*a.identity,*b.identity));};
    const auto same_target=[](const TargetReference& a,const TargetReference& b){
        return a.kind==b.kind && a.channel==b.channel && a.hid==b.hid && a.hid_relative==b.hid_relative && a.hat_mask==b.hat_mask;};
    const auto same_condition=[](const BindingCondition& a,const BindingCondition& b){
        return a.layer==b.layer && a.chord_buttons==b.chord_buttons &&
            a.mode==b.mode && a.threshold_ns==b.threshold_ns;};
    const auto& old_profile=plan_.configuration();
    const auto& new_profile=candidate.plan_.configuration();
    if(old_profile.gyro_clutch && new_profile.gyro_clutch &&
       same_source(old_profile.gyro_clutch->source,new_profile.gyro_clutch->source) &&
       old_profile.gyro_clutch->settings==new_profile.gyro_clutch->settings)
        candidate.gyro_clutch_=gyro_clutch_;
    else for(const auto& [key,source]:candidate.state_.sources())candidate.update_gyro_clutch(key);
    bool retain_temporal=old_profile.bindings.size()==new_profile.bindings.size() &&
        old_profile.layers.size()==new_profile.layers.size();
    for(std::size_t i=0;retain_temporal && i<old_profile.bindings.size();++i){
        const auto& a=old_profile.bindings[i];const auto& b=new_profile.bindings[i];
        retain_temporal=a.id==b.id && a.enabled==b.enabled &&
            same_source(a.source,b.source) && same_condition(a.condition,b.condition) &&
            !a.button_behavior && !b.button_behavior &&
            !(a.axis_digital&&a.axis_digital->release_threshold) &&
            !(b.axis_digital&&b.axis_digital->release_threshold);
    }
    for(std::size_t i=0;retain_temporal && i<old_profile.layers.size();++i){
        const auto& a=old_profile.layers[i];const auto& b=new_profile.layers[i];
        retain_temporal=a.layer==b.layer && a.mode==b.mode && same_source(a.button,b.button);
    }
    if(retain_temporal)candidate.temporal_=temporal_;
    const auto motion_bindings=[](const BasicProfile& p){
        std::vector<const BasicBinding*> result;
        for(const auto& binding:p.bindings)if(binding.enabled && binding.axis_motion)result.push_back(&binding);
        return result;};
    const auto old_motion=motion_bindings(old_profile),new_motion=motion_bindings(new_profile);
    const auto advanced_motion=[](const BasicProfile& p){
        return std::any_of(p.bindings.begin(),p.bindings.end(),[](const auto& b){
            return b.flick || b.stick_processing || b.trigger_processing || b.axis_range || b.scalar_control;
        });};
    // Advanced paired axes and Flick own calibration/neutral history. Rebuild
    // it on profile application rather than retaining a stale held velocity or
    // fractional turn from a different curve/calibration.
    bool retain_motion=old_motion.size()==new_motion.size() &&
        !advanced_motion(old_profile) && !advanced_motion(new_profile);
    for(std::size_t i=0;retain_motion && i<old_motion.size();++i){
        const auto& a=*old_motion[i];const auto& b=*new_motion[i];
        const auto& x=*a.axis_motion;const auto& y=*b.axis_motion;
        // A Processing chain is stateless but its private operation list is
        // intentionally opaque here; rebase motion rather than assume equality.
        retain_motion=!a.processing && !b.processing && a.id==b.id &&
            same_source(a.source,b.source) && same_target(a.target,b.target) &&
            same_condition(a.condition,b.condition) &&
            std::tie(x.vertical,x.sign,x.counts_per_second,x.max_gap_ns)==
            std::tie(y.vertical,y.sign,y.counts_per_second,y.max_gap_ns);
    }
    if(retain_motion)candidate.basic_motion_=basic_motion_;
    const auto same_gyro=[&](const GyroConfig& a,const GyroConfig& b){
        if(a.aim_shaping!=b.aim_shaping)return false;
        const auto& x=a.shaping;const auto& y=b.shaping;
        const bool mouse=bool(a.mouse_mapping)==bool(b.mouse_mapping) &&
            (!a.mouse_mapping || (a.mouse_mapping->game_counts_per_360==b.mouse_mapping->game_counts_per_360 &&
                                  a.mouse_mapping->natural_sensitivity==b.mouse_mapping->natural_sensitivity));
        const bool stick=a.joystick_mapping==b.joystick_mapping;
        return std::tie(a.horizontal_axis,a.vertical_axis,a.horizontal_sign,a.vertical_sign,
            a.horizontal_counts_per_radian,a.vertical_counts_per_radian,a.max_gap_ns)==
            std::tie(b.horizontal_axis,b.vertical_axis,b.horizontal_sign,b.vertical_sign,
            b.horizontal_counts_per_radian,b.vertical_counts_per_radian,b.max_gap_ns) &&
            std::tie(x.deadzone_rad_s,x.reduction_end_rad_s,x.acceleration_min_rad_s,
                x.acceleration_max_rad_s,x.acceleration_max_multiplier,x.curve,x.curve_strength,x.control_point,x.segment_bends,x.control_point_smooth,x.boundary_smooth)==
            std::tie(y.deadzone_rad_s,y.reduction_end_rad_s,y.acceleration_min_rad_s,
                y.acceleration_max_rad_s,y.acceleration_max_multiplier,y.curve,y.curve_strength,y.control_point,y.segment_bends,y.control_point_smooth,y.boundary_smooth) &&
            mouse && stick && a.virtual_imu==b.virtual_imu &&
            bool(a.joystick_x_target)==bool(b.joystick_x_target) &&
            (!a.joystick_x_target || same_target(*a.joystick_x_target,*b.joystick_x_target)) &&
            same_target(a.joystick_y_target,b.joystick_y_target);};
    const auto gyro_bindings=[](const BasicProfile& p){
        std::vector<const BasicBinding*> result;
        for(const auto& binding:p.bindings)if(binding.enabled && binding.gyro)result.push_back(&binding);
        return result;};
    const auto old_gyro=gyro_bindings(plan_.configuration());
    const auto new_gyro=gyro_bindings(candidate.plan_.configuration());
    bool retain_simple=old_gyro.size()==new_gyro.size();
    for(std::size_t i=0;retain_simple && i<old_gyro.size();++i){
        const auto& a=*old_gyro[i];const auto& b=*new_gyro[i];
        retain_simple=a.id==b.id && same_source(a.source,b.source) && same_target(a.target,b.target) &&
            a.condition.layer==b.condition.layer && a.condition.chord_buttons==b.condition.chord_buttons &&
            a.condition.mode==b.condition.mode && a.condition.threshold_ns==b.condition.threshold_ns &&
            same_gyro(*a.gyro,*b.gyro);
    }
    if(retain_simple){candidate.gyro_=gyro_;candidate.gyro_.reset_posture();}
    const auto same_quaternion=[&](const quaternion_motion::Config& a,const quaternion_motion::Config& b){
        if(a.aim_shaping!=b.aim_shaping)return false;
        const auto& x=a.shaping;const auto& y=b.shaping;
        const auto& m=a.motion_processing;const auto& n=b.motion_processing;
        const bool laser=bool(a.laser_pointer)==bool(b.laser_pointer) &&
            (!a.laser_pointer || std::tie(a.laser_pointer->target,
                a.laser_pointer->stick_full_scale_rad,a.laser_pointer->horizontal_sign,a.laser_pointer->vertical_sign,a.laser_pointer->gravity_horizontal_fallback,a.laser_pointer->local_equator_mouse,a.laser_pointer->gravity_ray_mouse,a.laser_pointer->strategy)==
                std::tie(b.laser_pointer->target,
                b.laser_pointer->stick_full_scale_rad,b.laser_pointer->horizontal_sign,b.laser_pointer->vertical_sign,b.laser_pointer->gravity_horizontal_fallback,b.laser_pointer->local_equator_mouse,b.laser_pointer->gravity_ray_mouse,b.laser_pointer->strategy));
        const bool mouse=bool(a.mouse_mapping)==bool(b.mouse_mapping) &&
            (!a.mouse_mapping || std::tie(a.mouse_mapping->game_counts_per_360,a.mouse_mapping->natural_sensitivity)==
             std::tie(b.mouse_mapping->game_counts_per_360,b.mouse_mapping->natural_sensitivity));
        const bool stick=a.joystick_mapping==b.joystick_mapping;
        return std::tie(a.id,a.gyro_field,a.accel_field,a.rotation_gain,
            a.joystick_x,a.joystick_y,a.joystick_x_hid,a.joystick_y_hid,
            a.native_imu_rotation_multiplier,a.virtual_imu,a.gravity_correction_per_second,a.mouse_counts_per_radian,a.max_gap_ns)==
            std::tie(b.id,b.gyro_field,b.accel_field,b.rotation_gain,
            b.joystick_x,b.joystick_y,b.joystick_x_hid,b.joystick_y_hid,
            b.native_imu_rotation_multiplier,b.virtual_imu,b.gravity_correction_per_second,b.mouse_counts_per_radian,b.max_gap_ns) &&
            std::tie(m.deadzone_rad_s,m.reduction_rad_s,m.sensitivity,m.acceleration_start_rad_s,
                m.acceleration_full_rad_s,m.acceleration_max_multiplier)==
            std::tie(n.deadzone_rad_s,n.reduction_rad_s,n.sensitivity,n.acceleration_start_rad_s,
                n.acceleration_full_rad_s,n.acceleration_max_multiplier) &&
            std::tie(x.deadzone_rad_s,x.reduction_end_rad_s,x.acceleration_min_rad_s,x.acceleration_max_rad_s,
                x.acceleration_max_multiplier,x.curve,x.curve_strength,x.control_point,x.segment_bends,x.control_point_smooth,x.boundary_smooth)==
            std::tie(y.deadzone_rad_s,y.reduction_end_rad_s,y.acceleration_min_rad_s,y.acceleration_max_rad_s,
                y.acceleration_max_multiplier,y.curve,y.curve_strength,y.control_point,y.segment_bends,y.control_point_smooth,y.boundary_smooth) && mouse && stick && laser;
    };
    const auto& old_quaternion=plan_.configuration().quaternion_motions;
    const auto& new_quaternion=candidate.plan_.configuration().quaternion_motions;
    const bool retain_quaternion=old_quaternion.size()==new_quaternion.size() &&
        std::equal(old_quaternion.begin(),old_quaternion.end(),new_quaternion.begin(),same_quaternion);
    if(retain_quaternion) {
        candidate.quaternion_motion_=quaternion_motion_;
        candidate.quaternion_axes_=quaternion_axes_;
        candidate.quaternion_mouse_residual_=quaternion_mouse_residual_;

    } else candidate.quaternion_motion_.inherit_sensors(quaternion_motion_,old_quaternion,new_quaternion);
    if(retain_simple && retain_quaternion && plan_.configuration().raw_imu==candidate.plan_.configuration().raw_imu)candidate.virtual_imu_=virtual_imu_;
    for (const auto& [key,source] : candidate.state_.sources())
        for (const auto& b : candidate.plan_.configuration().bindings)
            if (b.enabled && b.source.hid && b.source.matches(key) &&
                !source.field_index(*b.source.hid))
                throw std::invalid_argument("replacement Profile HID field unavailable");
    candidate.next_delivery_token_=next_delivery_token_;
    auto out = candidate.publish(); // no sensor replay; new baseline on next sample
    out.reset_digital_leases=true;
    delivery_owners_.swap(candidate.delivery_owners_);next_delivery_token_=candidate.next_delivery_token_;
    // Container swap transfers already built storage, without allocation.
    plan_.swap(candidate.plan_); state_.swap(candidate.state_);
    composer_.swap(candidate.composer_); temporal_.swap(candidate.temporal_);
    calibration_.swap(candidate.calibration_);
    gyro_clutch_.swap(candidate.gyro_clutch_);
    gyro_.swap(candidate.gyro_);
    quaternion_axes_.swap(candidate.quaternion_axes_);
    quaternion_mouse_residual_.swap(candidate.quaternion_mouse_residual_);
    virtual_imu_.swap(candidate.virtual_imu_);
    camera_actions_.swap(candidate.camera_actions_);
    basic_motion_.swap(candidate.basic_motion_); quaternion_motion_.swap(candidate.quaternion_motion_);
    return out;
}
UnifiedOutputFrame CoreProcessor::reset() { gyro_clutch_.clear(); state_.clear(); temporal_.clear(); gyro_.clear(); calibration_.clear(); basic_motion_.clear(); camera_actions_.clear(); quaternion_motion_.clear(); quaternion_axes_.clear();quaternion_mouse_residual_.clear();virtual_imu_.clear();stopped_ = false; return publish(); }
UnifiedOutputFrame CoreProcessor::shutdown() { gyro_clutch_.clear(); state_.clear(); temporal_.clear(); gyro_.clear(); calibration_.clear(); basic_motion_.clear(); camera_actions_.clear(); quaternion_motion_.clear(); quaternion_axes_.clear();quaternion_mouse_residual_.clear();virtual_imu_.clear();stopped_ = true; return publish(); }
void CoreProcessor::confirm_source_liveness(const SourceKey& key,std::uint64_t now) {
    if(stopped_ || now<logical_time_ || !state_.find(key))return;
    basic_motion_.confirm_liveness(plan_.configuration(),key,now);
}
std::optional<std::uint64_t> CoreProcessor::next_deadline() const noexcept {
    auto next=temporal_.next_deadline();
    if(const auto d=gyro_.next_deadline();d&&(!next||*d<*next))next=d;
    if(const auto d=camera_actions_.next_deadline();d&&(!next||*d<*next))next=d;
    for(const auto& [key,source]:state_.sources())if(!source.touch_actions.empty() && source.current.timestamp_ns<=UINT64_MAX-250000000){const auto deadline=source.current.timestamp_ns+250000000;if(!next||deadline<*next)next=deadline;}
    if(const auto motion=basic_motion_.next_deadline(plan_.configuration());motion && (!next || *motion<*next))next=motion;
    for(const auto& [key,held]:virtual_imu_)if(!held.expired && held.deadline_ns &&
        (!next || held.deadline_ns<*next))next=held.deadline_ns;
    return next;
}
UnifiedOutputFrame CoreProcessor::advance_time(std::uint64_t now) {
    if (stopped_) throw std::logic_error("Core is shut down; reset before reuse");
    if (now < logical_time_) throw std::invalid_argument("Core logical time regression");
    std::vector<OutputEvent> transitions;
    std::vector<UnifiedOutputFrame> states;
    const bool ordered=std::any_of(plan_.configuration().bindings.begin(),plan_.configuration().bindings.end(),
        [](const auto& b){return b.enabled&&(b.button_behavior.has_value()||b.camera_action.has_value());});
    const auto held_motion=basic_motion_.advance(plan_.configuration(),now);
    bool sensor_expired=false;
    // Catch up in deadline order, including when the external scheduler wakes
    // late. Equal-time expirations compose together in stable target order.
    while (const auto due = next_deadline()) {
        if (*due > now) break;
        logical_time_=*due;
        temporal_.advance(*due);
        gyro_.advance(*due);
        state_.expire_touch_actions(*due);
        for(auto& [key,held]:virtual_imu_)if(!held.expired && held.deadline_ns<=*due) {
            held.expired=true;sensor_expired=true;
        }
        auto frame = publish();
        if(ordered)states.push_back(std::move(frame));
        else transitions.insert(transitions.end(),frame.events.begin(),frame.events.end());
    }
    logical_time_ = now;
    temporal_.advance(now);
    state_.expire_touch_actions(now);
    auto out = publish();
    out.sensor_expiry_barrier=sensor_expired;
    composer_.append_motion(out,held_motion);
    out.events.insert(out.events.begin(),transitions.begin(),transitions.end());
    out.ordered_prefix=std::move(states);
    return out;
}

} // namespace mapper::core
