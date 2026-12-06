#pragma once

#include "contracts/hid_normalization.h"
#include <map>
#include <stdexcept>
#include "timing/arrival_cadence.h"
#include "timing/batch_window.h"
#include <algorithm>
#include <set>
#include <tuple>

namespace mapper::input {
using timing::ArrivalCadence;
// Consumer scheduling facts, not a device clock or an output adapter contract.
struct SampleSchedule {
    std::uint64_t stream{}, segment{}, sample_ns{}, interval_ns{};
    std::uint64_t batch_offset_ns{};
    std::optional<std::uint64_t> receipt_offset_ns;
};
struct PreparedInputStep {
    UnifiedPhysicalInputFrame frame;
    std::uint64_t offset_ns{};
};
// Consumer policy, independent of USB/HID transport and controller brands.
// Input's descriptor, raw report and clock provenance remain untouched. Only
// this private mapping view receives an estimated sample timeline when needed.
template<class SourceKey>
class SensorSampleStream {
    using Group = std::tuple<SourceKey, std::uint16_t, std::uint8_t>;
    struct Clock { ArrivalCadence cadence; std::uint64_t segment{1},epoch_offset{}; bool window_learned{},window_faster{},inferred_phase_started{}; };
    std::map<Group, Clock> clocks_;
    // Collections with the same report/count share a window observation only
    // when their combined exact values show the same coherent overlap.
    using WindowKey=std::tuple<SourceKey,std::uint8_t,std::size_t,std::vector<std::pair<std::uint16_t,std::uint8_t>>>;
    std::map<WindowKey,timing::BatchWindow> windows_;
    std::map<Group,std::uint64_t> delivery_streams_;
    std::map<SourceKey,std::vector<input::UnifiedPhysicalInputFrame>> startup_;
    std::map<SourceKey,std::uint64_t> initial_periods_;
    std::uint64_t next_stream_{1};
public:
    bool confirmed(const SourceKey& key) const {
        return std::all_of(windows_.begin(),windows_.end(),[&](const auto& entry){
            const auto& source=std::get<0>(entry.first);
            return source<key||key<source||entry.second.confirmed();
        });
    }
    void clear() { windows_.clear(); clocks_.clear(); delivery_streams_.clear(); startup_.clear(); initial_periods_.clear(); }
    void erase(const SourceKey& key) {
        startup_.erase(key); initial_periods_.erase(key);
        std::erase_if(windows_,[&](const auto& item){const auto& source=std::get<0>(item.first);return !(source<key)&&!(key<source);});
        std::erase_if(delivery_streams_,[&](const auto& item){const auto& source=std::get<0>(item.first);return !(source<key)&&!(key<source);});
        std::erase_if(clocks_,[&](const auto& item){const auto& source=std::get<0>(item.first);return !(source<key)&&!(key<source);});
    }
    std::vector<input::UnifiedPhysicalInputFrame> ready_reports(const input::UnifiedPhysicalInputFrame& f,const SourceKey& key) {
        const auto readings=normalize_hid_sensors(f);
        auto gyro=std::find_if(readings.begin(),readings.end(),[](const auto& r){return r.kind==HidSensorReading::Kind::Gyro;});
        if(gyro==readings.end()&&!readings.empty())gyro=readings.begin();
        std::set<std::uint16_t> ordinals;for(const auto& r:readings)ordinals.insert(r.sample_ordinal);
        const auto count=readings.empty()?f.sensor_samples.size():ordinals.size();
        const bool measured=readings.empty()?std::all_of(f.sensor_samples.begin(),f.sensor_samples.end(),[](const auto& s){return s.timing==input::SensorTiming::DeviceClockAnchored&&s.measurement_time;}):
            std::all_of(readings.begin(),readings.end(),[](const auto& s){return s.timing==input::SensorTiming::DeviceClockAnchored&&s.measurement_time;});
        const bool legacy_clock=readings.empty()&&f.sensor_samples.size()>1&&std::adjacent_find(f.sensor_samples.begin(),f.sensor_samples.end(),[](const auto& a,const auto& b){return a.timestamp_ns>=b.timestamp_ns;})==f.sensor_samples.end();
        // Buffer by logical source, never by sensor collection: paired sensors
        // share report ordering and must not replay an older collection later.
        if(initial_periods_.contains(key))return {f};
        auto pending_it=startup_.find(key);
        if(pending_it==startup_.end()&&(count<2||measured||legacy_clock))return {f};
        auto& pending=startup_[key];
        if(pending.empty()){pending.push_back(f);return {};}
        if(f.sequence<=pending.back().sequence||f.timestamp_ns<pending.back().timestamp_ns)throw std::invalid_argument("startup sensor report order regression");
        const auto gap=f.timestamp_ns-pending.front().timestamp_ns;
        if(!gap){if(pending.size()>=8)throw std::invalid_argument("sensor arrivals provide no measurable clock");pending.push_back(f);return {};}
        const auto period=gap/pending.size();
        if(period>250'000'000)throw std::invalid_argument("sensor startup clock interrupted");
        initial_periods_[key]=period;
        auto reports=std::move(pending);startup_.erase(key);reports.push_back(f);return reports;
    }

    std::uint64_t startup_delay(const SourceKey& key) const {const auto it=initial_periods_.find(key);return it==initial_periods_.end()?0:it->second;}
    std::optional<SampleSchedule> delivery_time(const UnifiedPhysicalInputFrame& part,const SourceKey& key,bool batch,std::uint64_t offset=0) {
        if(!batch && std::none_of(windows_.begin(),windows_.end(),[&](const auto& w){
            const auto& source=std::get<0>(w.first);return !(source<key)&&!(key<source)&&w.second.faster_than_reports();
        }))return {};
        const auto readings=normalize_hid_sensors(part);
        const HidSensorReading* inferred=nullptr;
        const Clock* clock=nullptr;
        bool observed_faster=false;
        for(const auto& r:readings) {
            const auto c=clocks_.find({key,r.collection_index,r.report_id});
            if(c==clocks_.end()||!r.measurement_time||r.timing!=SensorTiming::ArrivalEstimated)continue;
            if(c->second.window_learned&&c->second.window_faster&&(!clock||c->second.cadence.interval<clock->cadence.interval)){
                inferred=&r;clock=&c->second;observed_faster=true;
            }
        }
        // Compare the reconstructed sample clock with physical report cadence.
        // A fast stream keeps its phase across packets containing 1 or 2 new
        // samples. A slow stream does not pace the intervening ordinary controls.
        const bool faster=inferred&&observed_faster;
        if(!batch&&!faster)return {};
        // A logical device can multiplex independent physical collections.
        // Their delivery phases must not advance or delay one another.
        const Group group{key,readings.empty()?UINT16_MAX:readings.front().collection_index,
            readings.empty()?std::uint8_t{0}:readings.front().report_id};
        auto stream=delivery_streams_.find(group);
        if(stream==delivery_streams_.end()) {
            if(next_stream_==UINT64_MAX)throw std::overflow_error("sample stream identity overflow");
            stream=delivery_streams_.emplace(group,next_stream_++).first;
        }
        if(part.timestamp_ns>UINT64_MAX-offset)throw std::overflow_error("sample delivery clock overflow");
        if(faster) {
            const auto sample=inferred->measurement_time->timestamp_ns-clock->epoch_offset;
            const auto delay=startup_delay(key);
            const auto wait=sample>=part.timestamp_ns ? delay+sample-part.timestamp_ns :
                delay>part.timestamp_ns-sample?delay-(part.timestamp_ns-sample):0;
            SampleSchedule schedule{stream->second,clock->segment,sample,clock->cadence.interval};
            schedule.batch_offset_ns=wait;schedule.receipt_offset_ns=wait;return schedule;
        }
        return SampleSchedule{stream->second,1,part.timestamp_ns+offset,5'000'000};
    }
    std::vector<PreparedInputStep> split_steps(const input::UnifiedPhysicalInputFrame& frame, const SourceKey& source) {
        const auto readings=normalize_hid_sensors(frame);
        std::set<std::uint16_t> ordinals;
        for(const auto& r:readings)ordinals.insert(r.sample_ordinal);
        if(readings.empty())for(std::size_t i=0;i<frame.sensor_samples.size();++i) {
            if(i>=64)throw std::invalid_argument("sensor batch exceeds ordered delivery limit");
            ordinals.insert(static_cast<std::uint16_t>(i));
        }
        if(ordinals.size()>64)throw std::invalid_argument("sensor batch exceeds ordered delivery limit");
        if(ordinals.empty())return {};

        auto prepared=frame;
        std::map<std::pair<std::uint16_t,std::uint8_t>,std::vector<HidSensorReading>> groups;
        for(const auto& r:readings)groups[{r.collection_index,r.report_id}].push_back(r);
        const auto estimate=[&](std::uint16_t collection,std::uint8_t report,std::uint64_t arrival,std::size_t size,std::uint64_t inferred=0,bool reset=false) {
            auto& clock=clocks_[{source,collection,report}];auto& cadence=clock.cadence;
            if(reset){++clock.segment;cadence=ArrivalCadence{};clock.inferred_phase_started=false;}

            if(!cadence.started){
                cadence.timeline=arrival;
                if(const auto initial=initial_periods_.find(source);initial!=initial_periods_.end()){
                    cadence.interval=std::max<std::uint64_t>(1,initial->second/size);
                    cadence.remainder=initial->second%size;
                }
            }
            const bool gap=cadence.started && arrival>cadence.last_arrival && arrival-cadence.last_arrival>250'000'000;
            if(gap){if(clock.segment==UINT64_MAX)throw std::overflow_error("sensor segment overflow");++clock.segment;cadence.timeline=arrival;}
            const bool first=!cadence.started;
            auto period=cadence.observe(arrival,size);
            // Until a second arrival establishes cadence, use a marked
            // consumer estimate. It is never exposed as a hardware clock.
            if(first)period=cadence.interval;
            if(inferred){period=inferred;cadence.interval=inferred;cadence.remainder=0;}
            if(first||gap)clock.epoch_offset=period;
            if(inferred) {
                // Arrival bounds the end of the newly appended window. A
                // slowly corrected phase prevents summing changing rate
                // estimates into unbounded delay, without copying packet
                // jitter into every sample interval. Device clocks bypass this.
                if(period>UINT64_MAX/size)throw std::overflow_error("sensor batch duration overflow");
                const auto span=period*size;
                if(!clock.inferred_phase_started||gap) {
                    if(clock.segment==UINT64_MAX)throw std::overflow_error("sensor segment overflow");
                    ++clock.segment;clock.inferred_phase_started=true;clock.epoch_offset=0;
                    cadence.timeline=arrival>=span?arrival-span:0;
                } else {
                    if(cadence.timeline>UINT64_MAX-span)throw std::overflow_error("sensor timeline overflow");
                    const auto end=cadence.timeline+span;
                    const auto error=arrival>end?arrival-end:end-arrival;
                    // Slow phase correction is only for ordinary receipt
                    // jitter. A real interruption cannot be repaid over many
                    // seconds, nor integrated as if the missing motion were
                    // known. Re-anchor a new consumer segment instead.
                    // Keep a host-jitter allowance for high-rate streams too:
                    // four 8kHz samples are not a meaningful outage threshold.
                    const auto horizon=std::max<std::uint64_t>(32'000'000,span>UINT64_MAX/4?UINT64_MAX:span*4);
                    if(error>horizon) {
                        if(clock.segment==UINT64_MAX)throw std::overflow_error("sensor segment overflow");
                        ++clock.segment;clock.epoch_offset=0;
                        cadence.timeline=arrival>=span?arrival-span:0;
                    } else {
                        const auto limit=std::max<std::uint64_t>(1,period/64);
                        if(arrival>end)cadence.timeline+=std::min(arrival-end,limit);
                        else cadence.timeline-=std::min({end-arrival,limit,cadence.timeline});
                    }
                }
            }
            std::vector<input::SensorMeasurementTime> times;
            for(std::size_t i=0;i<size;++i) {
                const auto extra=(cadence.remainder*(i+1))/size-(cadence.remainder*i)/size;
                if(period) {
                    if(cadence.timeline>UINT64_MAX-period-extra)throw std::overflow_error("sensor timeline overflow");
                    cadence.timeline+=period+extra;
                }
                times.push_back({cadence.timeline,clock.segment});
            }
            return times;
        };
        using Cluster=std::pair<std::uint8_t,std::size_t>;
        std::map<Cluster,std::vector<std::pair<std::uint16_t,std::uint8_t>>> clusters;
        for(auto& [group,batch]:groups) {
            std::stable_sort(batch.begin(),batch.end(),[](const auto& a,const auto& b){return a.sample_ordinal<b.sample_ordinal;});
            const bool measured=std::all_of(batch.begin(),batch.end(),[](const auto& r){return r.timing==SensorTiming::DeviceClockAnchored&&r.measurement_time;});
            if(measured)continue;
            std::set<std::uint16_t> indices;for(const auto& r:batch)indices.insert(r.sample_ordinal);
            if(indices.size()>1)clusters[{group.second,indices.size()}].push_back(group);
        }
        std::map<std::pair<std::uint16_t,std::uint8_t>,timing::BatchWindow::Selection> selections;
        for(const auto& [cluster,members]:clusters) {
            timing::BatchWindow::Batch tokens(cluster.second);
            for(const auto& group:members) {
                const auto& batch=groups.at(group);
                std::map<std::uint16_t,std::size_t> indices;
                for(const auto& r:batch)if(!indices.contains(r.sample_ordinal))indices.emplace(r.sample_ordinal,indices.size());
                for(const auto& r:batch) {
                    auto& token=tokens[indices.at(r.sample_ordinal)];
                    token.push_back(static_cast<unsigned>(r.kind));token.push_back(r.occurrence);
                    for(unsigned axis=0;axis<3;++axis){token.push_back(r.present[axis]);token.push_back(r.logical[axis]);}
                }
            }
            // Equal report IDs/counts do not establish a shared sensor. Keep
            // the participating standard HID collections in the window key.
            const auto arrival=groups.at(members.front()).front().source_arrival_timestamp_ns;
            const auto selected=windows_[{source,cluster.first,cluster.second,members}].observe(tokens,arrival);
            for(const auto& group:members)selections.emplace(group,selected);
        }
        for(auto& [group,batch]:groups) {
            // Gyro and acceleration within one collection share each instant.
            batch.erase(std::unique(batch.begin(),batch.end(),[](const auto& a,const auto& b){return a.sample_ordinal==b.sample_ordinal;}),batch.end());
            const bool measured=std::all_of(batch.begin(),batch.end(),[](const auto& r){return r.timing==SensorTiming::DeviceClockAnchored&&r.measurement_time;});
            if(measured)continue;
            std::uint64_t inferred=0;bool changed=false;
            auto& group_clock=clocks_[{source,group.first,group.second}];
            group_clock.window_learned=group_clock.window_faster=false;
            if(const auto chosen=selections.find(group);chosen!=selections.end()) {
                group_clock.window_learned=chosen->second.mode!=timing::BatchWindow::Mode::Independent;
                group_clock.window_faster=chosen->second.faster;
                std::vector<HidSensorReading> retained;
                for(const auto i:chosen->second.indices)retained.push_back(batch.at(i));
                batch=std::move(retained);
                // Independent samples divide the measured report interval with
                // its integer remainder. Rounding an inferred per-sample mean
                // first would introduce a discontinuity at every batch boundary.
                inferred=group_clock.window_learned?chosen->second.period_ns:0;
                changed=chosen->second.changed;
                std::set<std::uint16_t> keep;for(const auto& r:batch)keep.insert(r.sample_ordinal);
                std::erase_if(prepared.hid_report_fields,[&](const auto& v){
                    if(v.field_index>=prepared.hid_description->fields.size())return false;
                    const auto& f=prepared.hid_description->fields[v.field_index];
                    return f.link_collection==group.first&&f.report_id==group.second&&v.usage_page==0x20&&
                        ((v.usage>=0x453&&v.usage<=0x455)||(v.usage>=0x457&&v.usage<=0x459))&&!keep.contains(v.sample_ordinal);
                });
                std::erase_if(prepared.hid_sensor_sample_times,[&](const auto& t){return t.collection_index==group.first&&!keep.contains(t.sample_ordinal);});
            }
            if(batch.empty())continue; // packet controls still flow below
            const auto times=estimate(group.first,group.second,batch.front().source_arrival_timestamp_ns,batch.size(),inferred,changed);
            for(std::size_t i=0;i<batch.size();++i) {
                const auto& r=batch[i];
                auto it=std::find_if(prepared.hid_sensor_sample_times.begin(),prepared.hid_sensor_sample_times.end(),[&](const auto& t){return t.collection_index==r.collection_index&&t.sample_ordinal==r.sample_ordinal;});
                input::HidSensorSampleTime time{r.collection_index,r.sample_ordinal,r.timestamp_ns,r.source_arrival_timestamp_ns,input::SensorTiming::ArrivalEstimated,times[i]};
                if(it==prepared.hid_sensor_sample_times.end())prepared.hid_sensor_sample_times.push_back(time);else *it=time;
            }
        }
        if(readings.empty() && !prepared.sensor_samples.empty()) {
            const bool measured=std::all_of(prepared.sensor_samples.begin(),prepared.sensor_samples.end(),[](const auto& s){return s.timing==input::SensorTiming::DeviceClockAnchored&&s.measurement_time.has_value();});
            const bool legacy_host=std::all_of(prepared.sensor_samples.begin(),prepared.sensor_samples.end(),[](const auto& s){return s.timing==input::SensorTiming::Unspecified&&!s.measurement_time;}) &&
                (prepared.sensor_samples.size()==1 || std::adjacent_find(prepared.sensor_samples.begin(),prepared.sensor_samples.end(),[](const auto& a,const auto& b){return a.timestamp_ns>=b.timestamp_ns;})==prepared.sensor_samples.end());
            if(legacy_host)for(auto& sample:prepared.sensor_samples){sample.measurement_time=input::SensorMeasurementTime{sample.timestamp_ns,1};sample.timing=input::SensorTiming::ArrivalEstimated;}
            else if(!measured){const auto times=estimate(UINT16_MAX,0,prepared.sensor_samples.front().source_arrival_timestamp_ns,prepared.sensor_samples.size());
                for(std::size_t i=0;i<times.size();++i){prepared.sensor_samples[i].measurement_time=times[i];prepared.sensor_samples[i].timing=input::SensorTiming::ArrivalEstimated;}}
        }
        // Merge groups by elapsed time within their own clock, not by an
        // ordinal shared between unrelated collections. Different device clock
        // origins are never compared directly. Single-sample state joins at 0.
        using Sample=std::pair<std::uint16_t,std::uint16_t>;
        std::map<std::uint64_t,std::set<Sample>> instants;
        const auto normalized=normalize_hid_sensors(prepared);
        std::map<std::pair<std::uint16_t,std::uint8_t>,std::uint64_t> bases;
        for(const auto& r:normalized){
            const auto group=std::pair(r.collection_index,r.report_id);
            const auto t=r.measurement_time?r.measurement_time->timestamp_ns:0;
            auto [it,added]=bases.emplace(group,t);
            if(!added)it->second=std::min(it->second,t);
        }
        for(const auto& r:normalized){
            const auto t=r.measurement_time?r.measurement_time->timestamp_ns:0;
            instants[t-bases.at({r.collection_index,r.report_id})].insert({r.collection_index,r.sample_ordinal});
        }
        if(readings.empty())for(const auto ordinal:ordinals){
            const auto& sample=prepared.sensor_samples[ordinal];
            const auto first=prepared.sensor_samples.front().measurement_time;
            const auto offset=sample.measurement_time&&first?sample.measurement_time->timestamp_ns-first->timestamp_ns:0;
            instants[offset].insert({UINT16_MAX,ordinal});
        }
        // A repeated sensor window is not a repeated packet: its ordinary
        // controls and relative deltas must still be consumed exactly once.
        if(instants.empty()){prepared.sensor_samples.clear();return {{std::move(prepared),0}};}
        std::vector<PreparedInputStep> result;
        for(const auto& [offset,selected]:instants) {
            if(offset>250'000'000)throw std::invalid_argument("sample batch span exceeds reconstruction limit");
            auto part=prepared;
            std::erase_if(part.hid_report_fields,[&](const auto& v){
                if(v.usage_page!=0x20||!((v.usage>=0x453&&v.usage<=0x455)||(v.usage>=0x457&&v.usage<=0x459)))return false;
                return v.field_index>=prepared.hid_description->fields.size()||!selected.contains({prepared.hid_description->fields[v.field_index].link_collection,v.sample_ordinal});
            });
            std::erase_if(part.hid_sensor_sample_times,[&](const auto& t){return !selected.contains({t.collection_index,t.sample_ordinal});});
            part.sensor_samples.clear();
            if(normalized.empty() && !selected.empty()) {
                const auto ordinal=selected.begin()->second;
                part.sensor_samples.push_back(prepared.sensor_samples.at(ordinal));
                const auto& sample=part.sensor_samples.back();
                part.gyro=sample.gyro;part.accel=sample.accel;part.sensor_timestamp_ns=sample.timestamp_ns;
            }
            // A packet's relative delta occurs once. Absolute controls are
            // retained; unchanged held values do not become repeated presses.
            if(!result.empty())std::erase_if(part.hid_report_fields,[](const auto& value){return value.relative;});
            result.push_back({std::move(part),offset});
        }
        return result;
    }
};
} // namespace mapper::input
