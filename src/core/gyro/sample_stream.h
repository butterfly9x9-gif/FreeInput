#pragma once

#include "core/state/input_state.h"
#include "core/gyro/arrival_cadence.h"
#include <algorithm>
#include <set>
#include <tuple>

namespace mapper::core {
// Consumer policy, independent of USB/HID transport and controller brands.
// Input's descriptor, raw report and clock provenance remain untouched. Only
// this private mapping view receives an estimated sample timeline when needed.
class SensorSampleStream {
    using Group = std::tuple<SourceKey, std::uint16_t, std::uint8_t>;
    struct Clock { ArrivalCadence cadence; std::uint64_t segment{1}; };
    std::map<Group, Clock> clocks_;
    std::map<Group,std::uint64_t> delivery_streams_;
    std::map<SourceKey,std::vector<input::UnifiedPhysicalInputFrame>> startup_;
    std::map<SourceKey,std::uint64_t> initial_periods_;
    std::uint64_t next_stream_{1};
public:
    void clear() { clocks_.clear(); delivery_streams_.clear(); startup_.clear(); initial_periods_.clear(); }
    void erase(const SourceKey& key) {
        startup_.erase(key); initial_periods_.erase(key);
        std::erase_if(delivery_streams_,[&](const auto& item){const auto& source=std::get<0>(item.first);return !(source<key)&&!(key<source);});
        std::erase_if(clocks_,[&](const auto& item){const auto& source=std::get<0>(item.first);return !(source<key)&&!(key<source);});
    }
    std::vector<input::UnifiedPhysicalInputFrame> ready_reports(const input::UnifiedPhysicalInputFrame& f,const SourceKey& key) {
        const auto readings=SourceState{f,{}}.sensor_readings();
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
    std::optional<SensorDeliveryTime> delivery_time(const input::UnifiedPhysicalInputFrame& part,const SourceKey& key,bool batch) {
        const auto readings=SourceState{part,{}}.sensor_readings();
        auto gyro=std::find_if(readings.begin(),readings.end(),[](const auto& r){return r.kind==HidSensorReading::Kind::Gyro;});
        if(gyro==readings.end()&&!readings.empty())gyro=readings.begin();
        const Group group{key,gyro!=readings.end()?gyro->collection_index:UINT16_MAX,gyro!=readings.end()?gyro->report_id:0};
        auto stream=delivery_streams_.find(group);
        if(stream==delivery_streams_.end()) {
            if(!batch)return {};
            if(next_stream_==UINT64_MAX)throw std::overflow_error("sensor stream identity overflow");
            stream=delivery_streams_.emplace(group,next_stream_++).first;
        }
        if(gyro!=readings.end()&&gyro->measurement_time)return SensorDeliveryTime{stream->second,gyro->measurement_time->segment,gyro->measurement_time->timestamp_ns,5'000'000};
        if(!part.sensor_samples.empty()&&part.sensor_samples.front().measurement_time){const auto time=*part.sensor_samples.front().measurement_time;return SensorDeliveryTime{stream->second,time.segment,time.timestamp_ns,5'000'000};}
        return {};
    }
    std::vector<input::UnifiedPhysicalInputFrame> split(const input::UnifiedPhysicalInputFrame& frame, const SourceKey& source) {
        const SourceState probe{frame,{}};
        const auto readings=probe.sensor_readings();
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
        const auto estimate=[&](std::uint16_t collection,std::uint8_t report,std::uint64_t arrival,std::size_t size) {
            auto& clock=clocks_[{source,collection,report}];auto& cadence=clock.cadence;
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
        for(auto& [group,batch]:groups) {
            std::stable_sort(batch.begin(),batch.end(),[](const auto& a,const auto& b){return a.sample_ordinal<b.sample_ordinal;});
            // Gyro and acceleration can share a Sensor Collection. They are
            // two vectors at one sample instant, not twice the sample rate.
            batch.erase(std::unique(batch.begin(),batch.end(),[](const auto& a,const auto& b){return a.sample_ordinal==b.sample_ordinal;}),batch.end());
            const bool measured=std::all_of(batch.begin(),batch.end(),[](const auto& r){return r.timing==input::SensorTiming::DeviceClockAnchored && r.measurement_time.has_value();});
            if(measured)continue;
            const auto times=estimate(group.first,group.second,batch.front().source_arrival_timestamp_ns,batch.size());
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
        std::vector<input::UnifiedPhysicalInputFrame> result;
        for(const auto ordinal:ordinals) {
            auto part=prepared;
            std::erase_if(part.hid_report_fields,[&](const auto& v){return v.usage_page==0x20&&((v.usage>=0x453&&v.usage<=0x455)||(v.usage>=0x457&&v.usage<=0x459))&&v.sample_ordinal!=ordinal;});
            std::erase_if(part.hid_sensor_sample_times,[&](const auto& t){return t.sample_ordinal!=ordinal;});
            part.sensor_samples.clear();
            if(ordinal<prepared.sensor_samples.size()) {
                part.sensor_samples.push_back(prepared.sensor_samples[ordinal]);
                const auto& sample=part.sensor_samples.back();
                part.gyro=sample.gyro;part.accel=sample.accel;part.sensor_timestamp_ns=sample.timestamp_ns;
            }
            // Relative input is a once-per-packet event, not an IMU sample.
            if(!result.empty())std::erase_if(part.hid_report_fields,[](const auto& value){return value.relative;});
            result.push_back(std::move(part));
        }
        return result;
    }
};
} // namespace mapper::core
