#include "core/gyro/simple_pipeline.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <stdexcept>

namespace mapper::core {
bool GyroPipeline::Key::operator<(const Key& k) const noexcept {
    if (logical < k.logical) return true;
    if (k.logical < logical) return false;
    if (binding != k.binding) return binding < k.binding;
    if (SourceKey{sensor,0} < SourceKey{k.sensor,0}) return true;
    if (SourceKey{k.sensor,0} < SourceKey{sensor,0}) return false;
    if (collection_index!=k.collection_index) return collection_index<k.collection_index;
    return report_id<k.report_id;
}
std::uint64_t ArrivalCadence::observe(std::uint64_t arrival,std::size_t samples) {
    if(!started) { started=true; last_arrival=arrival; return 0; }
    if(arrival<=last_arrival || !samples) return interval;
    const auto gap=arrival-last_arrival;
    last_arrival=arrival;
    // After a genuine long interruption, there is no evidence for how many
    // physical samples were taken or retained. Rebase this report without
    // turning the silence into movement; learn the new cadence thereafter.
    if(gap>250'000'000) {
        arrival_count=arrival_next=gap_count=gap_next=0;
        arrival_sum=gap_sum=long_sum=remainder=0;
        long_count=fast_count=0;fast_sum=0;fast_confirmed=false;slow_confirmed=false;interval=5'000'000;
        return 0;
    }
    if(arrival_count==arrivals.size()) arrival_sum-=arrivals[arrival_next];
    else ++arrival_count;
    arrivals[arrival_next]=gap;arrival_sum+=gap;
    arrival_next=(arrival_next+1)%arrivals.size();
    const auto record=[&](std::uint64_t accepted) {
        if(gap_count==gaps.size()) gap_sum-=gaps[gap_next];
        else ++gap_count;
        gaps[gap_next]=accepted;gap_sum+=accepted;
        gap_next=(gap_next+1)%gaps.size();
        const auto report_period=gap_sum/gap_count;
        interval=report_period/samples;
        remainder=report_period%samples;
    };
    if(gap<500'000) {
        // Stable high-rate reports are not USB backlog merely because their
        // interval is below 0.5 ms (8 kHz is 125 us). Confirm repeated cadence
        // before switching from a slower learned rate to a fast one.
        const auto near=[](std::uint64_t a,std::uint64_t b){return (a>b?a-b:b-a)<=std::max<std::uint64_t>(a/3,2'000);};
        if(fast_confirmed&&near(samples*interval,gap))record(gap);
        else {
            if(!fast_count||!near(fast_sum/fast_count,gap)){fast_count=0;fast_sum=0;}
            ++fast_count;fast_sum+=gap;
            if(fast_count==3){const auto period=fast_sum/3;gaps.fill(period);gap_sum=period*gaps.size();gap_count=gaps.size();gap_next=0;
                interval=period/samples;remainder=period%samples;fast_confirmed=true;fast_count=0;fast_sum=0;}
        }
        long_count=0;long_sum=0;
    } else if(gap<=30'000'000) {
        fast_count=0;fast_sum=0;fast_confirmed=false;
        long_count=0;long_sum=0;slow_confirmed=false;record(gap);
    } else if(gap>30'000'000 && gap<=std::numeric_limits<std::uint64_t>::max()/4) {
        const auto near=[](std::uint64_t a,std::uint64_t b) {
            const auto difference=a>b?a-b:b-a;
            return difference<=std::max<std::uint64_t>(a/2,2'000'000);
        };
        if(slow_confirmed && interval && near(samples*interval,gap)) {
            long_count=0;long_sum=0;record(gap);
        } else {
            if(!long_count || !near(long_sum/long_count,gap)) {long_count=0;long_sum=0;}
            ++long_count;long_sum+=gap;
            if(long_count==3) {
                const auto period=long_sum/3;
                gaps.fill(period);gap_sum=period*gaps.size();
                gap_count=gaps.size();gap_next=0;
                interval=period/samples;remainder=period%samples;slow_confirmed=true;
                long_count=0;long_sum=0;
            }
        }
    } else { long_count=0;long_sum=0; }
    unsigned long_gaps=0,short_gaps=0;
    std::uint64_t long_excess=0,short_deficit=0;
    const auto window_period=arrival_count?arrival_sum/arrival_count:0;
    for(std::size_t i=0;i<arrival_count;++i) {
        const auto observed=arrivals[i];
        if(observed>30'000'000) {++long_gaps;if(observed>window_period)long_excess+=observed-window_period;}
        if(observed<2'000'000) {++short_gaps;if(observed<window_period)short_deficit+=window_period-observed;}
    }
    if(arrival_count>=16 && long_gaps && short_gaps && long_excess<=3*short_deficit) {
        interval=window_period/samples;
        remainder=window_period%samples;
    }
    return interval;
}
void GyroPipeline::validate(const BasicProfile& p) {
    for (const auto& b : p.bindings) {
        if (b.source.kind != SourceKind::Gyro) {
            if (b.gyro) throw std::invalid_argument("Gyro config requires Gyro source");
            continue;
        }
        if(b.gyro && b.gyro->posture) {
            const auto& c=*b.gyro->posture;
            posture::validate(c);
            if(b.source.channel ||
               b.processing || b.axis_digital || b.axis_motion || b.button_behavior || b.camera_action ||
               b.condition.mode!=TemporalMode::Direct || b.target.hid_relative ||
               b.target.kind==TargetKind::Sensor || b.target.kind==TargetKind::MouseMotion ||
               (b.target.kind==TargetKind::Hat && !b.target.hat_mask))
                throw std::invalid_argument("invalid posture binding/thresholds/target");
            if(b.source.hid && (b.source.hid->usage_page!=0x20 || b.source.hid->usage!=0x457))
                throw std::invalid_argument("posture needs Angular Velocity X selector");
            continue;
        }
        if (!b.gyro || b.source.channel != 0 ||
            (b.target.kind != TargetKind::MouseMotion && b.target.kind != TargetKind::Axis && !(b.target.kind==TargetKind::Sensor && b.gyro->virtual_imu && b.target.hid==b.gyro->virtual_imu->gyro_x)) ||
            (b.target.kind == TargetKind::MouseMotion && b.target.channel != 0) ||
            b.processing || b.condition.mode != TemporalMode::Direct)
            throw std::invalid_argument("Gyro requires Mouse or Axis target and Direct conditions");
        if(b.source.hid && (b.source.hid->usage_page!=0x20 || b.source.hid->usage!=0x457))
            throw std::invalid_argument("HID Gyro selector must identify Angular Velocity X");
        const auto& g = *b.gyro;
        g.filter.validate();
        if(g.virtual_imu) {
            if(!g.virtual_imu->aim_match || !g.aim_shaping ||
               (b.target.kind==TargetKind::Sensor && (g.joystick_mapping || g.mouse_mapping)))
                throw std::invalid_argument("Simple Virtual IMU requires aim matching");
            g.virtual_imu->aim_match->validate();
            quaternion_motion::validate_imu_targets(*g.virtual_imu);
        }
        gyro_motion::validate(g.shaping);
        if(g.aim_shaping)gyro_motion::validate(*g.aim_shaping);
        if(g.mouse_mapping)gyro_motion::validate(*g.mouse_mapping);
        if(g.joystick_mapping)gyro_motion::validate(*g.joystick_mapping);
        if((b.target.kind==TargetKind::Axis && (!g.joystick_mapping || g.joystick_x_target)) ||
           (b.target.kind==TargetKind::MouseMotion && bool(g.joystick_mapping)!=bool(g.joystick_x_target)) ||
           (b.target.kind==TargetKind::Axis &&
            (g.mouse_mapping||g.joystick_y_target.kind!=TargetKind::Axis||
             g.joystick_y_target.hid_relative||b.target.hid_relative||
             (!b.target.hid&&!g.joystick_y_target.hid&&b.target.channel==g.joystick_y_target.channel))))
            throw std::invalid_argument("invalid Gyro target mapping");
        if(g.joystick_x_target && (g.joystick_x_target->kind!=TargetKind::Axis ||
           g.joystick_x_target->hid_relative || g.joystick_y_target.kind!=TargetKind::Axis ||
           bool(g.joystick_x_target->hid)!=bool(g.joystick_y_target.hid) ||
           (g.joystick_x_target->hid==g.joystick_y_target.hid &&
            (g.joystick_x_target->hid || g.joystick_x_target->channel==g.joystick_y_target.channel))))
            throw std::invalid_argument("invalid Gyro dual-output stick targets");
        if (g.horizontal_axis > 2 || g.vertical_axis > 2 ||
            (g.horizontal_sign != 1 && g.horizontal_sign != -1) ||
            (g.vertical_sign != 1 && g.vertical_sign != -1) || !g.max_gap_ns ||
            !std::isfinite(g.horizontal_counts_per_radian) || !std::isfinite(g.vertical_counts_per_radian) ||
            g.horizontal_counts_per_radian < 0 || g.vertical_counts_per_radian < 0)
            throw std::invalid_argument("invalid Gyro axes, signs, sensitivity or gap");
    }
}
void GyroPipeline::reconcile(const BasicProfile& p, const InputState& states, const TemporalState& temporal) {
    const auto stale=[&](const auto& entry) {
        const auto& k = entry.first;
        const auto* source = states.find(k.logical);
        const auto b = std::find_if(p.bindings.begin(),p.bindings.end(),[&](const auto& b) { return b.id == k.binding; });
        const bool hid_gyro=source && source->current.hid_description &&
            std::any_of(source->current.hid_description->fields.begin(),
                        source->current.hid_description->fields.end(),[](const auto& field){
                return field.usage_page==0x20 && field.usage==0x457;
            });
        return !source || b == p.bindings.end() ||
            (!source->current.capabilities.gyro && !hid_gyro) ||
            !temporal.allows(*b,k.logical,*source);
    };
    std::erase_if(history_,stale);
    std::erase_if(cadence_,stale);
}
void GyroPipeline::erase(const SourceKey& key,bool preserve_posture) {
    std::erase_if(history_,[&](const auto& e) { return !(e.first.logical < key) && !(key < e.first.logical) && !(preserve_posture && e.second.posture.ready()); });
    std::erase_if(cadence_,[&](const auto& e) {
        const auto h=history_.find(e.first);
        return !(e.first.logical < key) && !(key < e.first.logical) &&
            !(preserve_posture && h!=history_.end() && h->second.posture.ready());
    });
}
std::vector<MotionContribution> GyroPipeline::consume(const BasicProfile& p, const SourceKey& key,
                                                     const SourceState& source, const TemporalState& temporal,
                                                     std::vector<quaternion_motion::Result>& sensors) {
    std::vector<MotionContribution> out;
    if(!std::any_of(p.bindings.begin(),p.bindings.end(),[&](const auto& b){
        return b.enabled && b.source.kind==SourceKind::Gyro && b.source.matches(key);
    })) return out;
    const bool use_hid=source.current.hid_description &&
        std::any_of(source.current.hid_description->fields.begin(),
                    source.current.hid_description->fields.end(),[](const auto& field){
            return field.usage_page==0x20 && field.usage==0x457;
        });
    if (!use_hid && !source.current.capabilities.gyro) return out;
    const auto hid=use_hid?source.processed_sensor_readings():std::vector<HidSensorReading>{};
    for (const auto& b : p.bindings) {
        if (b.source.kind != SourceKind::Gyro || !temporal.allows(b,key,source)) continue;
        const auto& g = *b.gyro;
        const auto aim=g.aim_shaping.value_or(gyro_motion::legacy_aim(g.shaping,
            g.mouse_mapping?g.mouse_mapping->natural_sensitivity:1));
        MotionContribution motion{key,b.id};
        const auto sample=[&](const std::array<float,3>& rate,
                              std::uint64_t timestamp,
                              const std::optional<input::SensorMeasurementTime>& measurement_time,
                              input::SensorTiming timing,const Key& history_key,std::uint16_t ordinal=0,
                              std::optional<quaternion_motion::Vec3> legacy_accel={}) {
            auto& h = history_[history_key];
            (void)ordinal;(void)legacy_accel;
            const bool finite = std::all_of(rate.begin(),rate.end(),[](float v) { return std::isfinite(v); });
            if (!finite) { h.reset(); return; }
            const bool measurement=bool(measurement_time);
            const auto time=measurement?measurement_time->timestamp_ns:timestamp;
            const auto segment=measurement?measurement_time->segment:0;
            if (!h.initialized||h.measurement_clock!=measurement||h.segment!=segment||
                (measurement&&h.timing!=timing)) {
                h.reset();h.time=time;h.initialized=true;h.measurement_clock=measurement;h.segment=segment;h.timing=timing;
                if(g.posture)h.posture.begin();return;
            }
            if (time <= h.time) {
                // Duplicate: ignore. Backward: keep high-water mark, clear residual.
                if (time < h.time) {if(g.posture){h.reset();return;}h.filter.reset();h.x = h.y = 0;h.stick={};}
                return;
            }
            const auto elapsed = time - h.time;
            h.time = time;
            if (elapsed > g.max_gap_ns) { if(g.posture){h.reset();return;} h.filter.reset(); h.matched={}; h.x = h.y = 0;h.stick={};return; }
            const double dt = double(elapsed) * 1e-9;
            if(g.posture) {
                h.posture.advance(*g.posture,rate,dt,source.current.timestamp_ns);
                return;
            }
            // Each binding/source owns its filter. Select aim axes before statistics;
            // the unused physical axis must not influence W/D/P or Peak.
            const gyro_filter::AimRate2D aim_rate{
                rate[g.horizontal_axis]*g.horizontal_sign,
                rate[g.vertical_axis]*g.vertical_sign};
            const auto filtered=h.filter.process(aim_rate,dt,g.filter);
            const auto shaped=gyro_motion::aim_rate({filtered.x,filtered.y},aim);
            const auto [rx,ry]=shaped;
            const auto& id=key.identity;
            const gyro_motion::AngularMotion2D angle{{rx*dt,ry*dt},dt,time,segment,
                key.instance,source.current.sequence,
                {id.vendor_id,id.product_id,id.version,id.usage_page,id.usage,
                 id.interface_number,static_cast<std::uint16_t>(id.bus)},true};
            if(g.virtual_imu) {
                quaternion_motion::Result result{};
                result.motion_id=b.id;result.source_id=angle.source_id;result.source_instance=key.instance;
                result.source_report_sequence=angle.sequence;result.timestamp_ns=time;
                result.sample_ordinal=ordinal;result.host_arrival_ns=source.current.timestamp_ns;
                result.clock_segment=segment;result.interval_seconds=dt;
                result.time_basis=timing==input::SensorTiming::DeviceClockAnchored?
                    quaternion_motion::TimeBasis::DeviceMeasurement:quaternion_motion::TimeBasis::ArrivalEstimated;
                result.gravity_ray_motion=angle;
                result.imu=h.matched.advance(*g.virtual_imu->aim_match,angle);
                result.virtual_rotation=result.imu_virtual_rotation=h.matched.pose();
                result.aim_matched_imu=true;result.has_imu=true;sensors.push_back(result);
            }
            // One shaped angular sample feeds both optional target conversions.
            if(g.joystick_mapping)h.stick=gyro_motion::stick(angle.rate(),*g.joystick_mapping);
            if(b.target.kind!=TargetKind::MouseMotion)return;
            const double mouse_gain=g.mouse_mapping?gyro_motion::counts_per_radian({g.mouse_mapping->game_counts_per_360,1}):0;
            // Right-endpoint rectangular integration; rates already calibrated by Input.
            h.x += angle.radians[0] * (g.mouse_mapping?mouse_gain:g.horizontal_counts_per_radian);
            h.y += angle.radians[1] * (g.mouse_mapping?mouse_gain:g.vertical_counts_per_radian);
            // Bound representability rather than saturating into a spurious giant event.
            if (!std::isfinite(h.x) || !std::isfinite(h.y) || std::abs(h.x) > 1'000'000 || std::abs(h.y) > 1'000'000) {
                h.x = h.y = 0; return;
            }
            // Correct only floating-point roundoff at an integer boundary,
            // not a deadzone or motion threshold. Keep genuine fractions.
            const auto whole = [](double v) {
                const double nearest = std::round(v);
                const double ulps = 16 * std::numeric_limits<double>::epsilon() * std::max(1.0,std::abs(v));
                return std::abs(v-nearest) <= ulps ? nearest : std::trunc(v);
            };
            const double x = whole(h.x), y = whole(h.y);
            h.x -= x; h.y -= y;
            motion.x += x; motion.y += y;
        };
        if(use_hid) {
            const auto selected=b.source.hid?source.field_index(*b.source.hid):std::nullopt;
            std::set<std::pair<std::uint16_t,std::uint8_t>> visited;
            for(const auto& reading:hid) {
                if(reading.kind!=HidSensorReading::Kind::Gyro ||
                   !std::all_of(reading.present.begin(),reading.present.end(),[](bool v){return v;})) continue;
                if(selected) {
                    const auto& field=source.current.hid_description->fields[*selected];
                    if(reading.collection_index!=field.link_collection ||
                       reading.report_id!=field.report_id) continue;
                }
                const auto group=std::pair{reading.collection_index,reading.report_id};
                if(!visited.insert(group).second)continue;
                const Key history_key{key,b.id,source.current.identity,group.first,group.second};
                std::vector<const HidSensorReading*> batch;
                for(const auto& item:hid)
                    if(item.kind==HidSensorReading::Kind::Gyro &&
                       item.collection_index==group.first && item.report_id==group.second &&
                       std::all_of(item.present.begin(),item.present.end(),[](bool v){return v;}))
                        batch.push_back(&item);
                // A Pair's logical frame may be clamped to the newer member's
                // delivery time. Cadence belongs to the active sensor
                // Collection's own Host report observation.
                const auto arrival=batch.front()->source_arrival_timestamp_ns;
                const bool device_clock=std::all_of(batch.begin(),batch.end(),[&](const auto* item){
                    return (source.consumer_sample_timing || item->timing==input::SensorTiming::DeviceClockAnchored) &&
                           item->measurement_time.has_value();
                });
                if(!device_clock && batch.size()>1)
                    std::stable_sort(batch.begin(),batch.end(),[](const auto* a,const auto* b){
                        return a->sample_ordinal<b->sample_ordinal;
                    });
                auto* cadence=device_clock?nullptr:&cadence_[history_key];
                const auto period=cadence?cadence->observe(arrival,batch.size()):0;
                if(device_clock)cadence_.erase(history_key);
                for(std::size_t index=0;index<batch.size();++index) {
                    const auto* item=batch[index];
                    if(device_clock) {
                        sample(item->si,item->timestamp_ns,item->measurement_time,item->timing,history_key,item->sample_ordinal);
                    } else {
                        // No Input-side estimate can control Mapper integration.
                        // The first report has no observed cadence and rebases.
                        const auto extra=(cadence->remainder*(index+1))/batch.size()-
                                         (cadence->remainder*index)/batch.size();
                        if(period && cadence->timeline<=std::numeric_limits<std::uint64_t>::max()-period-extra)
                            cadence->timeline+=period+extra;
                        sample(item->si,arrival,
                               input::SensorMeasurementTime{cadence->timeline,1},
                               input::SensorTiming::ArrivalEstimated,history_key,item->sample_ordinal);
                    }
                }
            }
        } else for (const auto& s : source.calibrated_legacy_samples?
                    *source.calibrated_legacy_samples:source.current.sensor_samples) {
            const Key history_key{key,b.id,s.source_identity,UINT16_MAX,0};
            const quaternion_motion::Vec3 accel{s.accel[0],s.accel[1],s.accel[2]};
            if((source.consumer_sample_timing || s.timing==input::SensorTiming::DeviceClockAnchored) && s.measurement_time)
                sample(s.gyro,s.timestamp_ns,s.measurement_time,s.timing,history_key,0,accel);
            else if(s.timing==input::SensorTiming::Unspecified && !s.measurement_time)
                sample(s.gyro,s.timestamp_ns,std::nullopt,s.timing,history_key,0,accel);
            else {
                auto& cadence=cadence_[history_key];
                const auto period=cadence.observe(s.source_arrival_timestamp_ns,1);
                if(period && cadence.timeline<=std::numeric_limits<std::uint64_t>::max()-period)
                    cadence.timeline+=period;
                sample(s.gyro,s.source_arrival_timestamp_ns,
                       input::SensorMeasurementTime{cadence.timeline,1},
                       input::SensorTiming::ArrivalEstimated,history_key,0,accel);
            }
        }
        if (motion.x || motion.y) out.push_back(motion);
    }
    return out;
}
std::vector<MappingContribution> GyroPipeline::axis_contributions(const BasicProfile& p) const {
    std::vector<MappingContribution> out;
    for(const auto& [key,h]:history_) {
        const auto it=std::find_if(p.bindings.begin(),p.bindings.end(),[&](const auto& b){
            return b.id==key.binding && b.enabled && b.gyro && (b.gyro->joystick_mapping || b.gyro->posture);
        });
        if(it==p.bindings.end()||!h.initialized)continue;
        if(it->gyro->posture) {
            if(h.posture.output())out.push_back({key.logical,it->id,it->target,
                it->target.kind==TargetKind::Axis?it->gyro->posture->value:1,it->priority});
            continue;
        }
        out.push_back({key.logical,it->id,it->gyro->joystick_x_target.value_or(it->target),h.stick[0],it->priority});
        out.push_back({key.logical,it->id,it->gyro->joystick_y_target,h.stick[1],it->priority});
    }
    return out;
}
std::optional<std::uint64_t> GyroPipeline::next_deadline() const noexcept {
    std::optional<std::uint64_t> result;
    for(const auto& [key,h]:history_)if(h.posture.deadline() && (!result || h.posture.deadline()<*result))result=h.posture.deadline();
    return result;
}
void GyroPipeline::advance(std::uint64_t now) {
    for(auto& [key,h]:history_)h.posture.expire(now);
}
void GyroPipeline::reset_posture() {
    std::erase_if(history_,[](const auto& item){return item.second.posture.ready();});
}
std::uint64_t GyroPipeline::posture_generation(const SourceKey& source,BindingId binding) const {
    std::uint64_t generation{};
    for(const auto& [key,h]:history_)if(key.binding==binding && !(key.logical<source) && !(source<key.logical))
        generation+=h.posture.generation();
    return generation;
}
} // namespace mapper::core
