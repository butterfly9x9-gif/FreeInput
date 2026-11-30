#pragma once

#include "core/gyro/arrival_cadence.h"
#include "contracts/physical_frame.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <optional>
#include <utility>
#include <vector>

namespace mapper::core::gyro_calibration {
// A key names a live logical source, physical sensor identity, HID collection,
// report and field occurrence. No device model or mapping binding owns bias.
struct Key {
    std::array<std::uint64_t,19> parts{};
    bool operator<(const Key& other) const noexcept { return parts<other.parts; }
};
enum class Status { Uncalibrated, Collecting, Ready, Recalibrating, Failed };
struct Event {
    Key key;
    Status status{Status::Uncalibrated};
    std::array<double,3> bias{};
    std::size_t samples{};
    std::uint64_t host_arrival_ns{};
    bool old_bias_retained{};
    bool bias_available{};
};
struct Result {
    std::optional<std::array<float,3>> corrected;
    bool bias_switched{}; // the current sample is a new baseline, not motion
};
class ZeroRateBias {
public:
    Result consume(const Key& key,const std::array<float,3>& rate,
                   std::optional<input::SensorMeasurementTime> measurement,
                   std::uint64_t arrival,std::size_t batch_size,std::size_t ordinal) {
        auto [entry,inserted]=states_.try_emplace(key);
        auto& s=entry->second;
        if(inserted && manual_requested_){s.status=Status::Recalibrating;emit(key,s,arrival);}
        if(!std::all_of(rate.begin(),rate.end(),[](float v){return std::isfinite(v);}))return {};
        if(s.seen_time && s.device_clock!=bool(measurement)) {
            // Measurement and Host-estimated timelines are unrelated. Keep a
            // proven bias, but start the new time basis without comparing it
            // to the old basis's high-water mark.
            s.seen_time=false;s.candidate={};
            if(!measurement)s.cadence={};
        }
        s.device_clock=bool(measurement);
        std::uint64_t time{},segment{};
        if(measurement) {time=measurement->timestamp_ns;segment=measurement->segment;}
        else {
            if(ordinal==0) {
                s.skip_report=s.cadence.started && arrival<=s.cadence.last_arrival;
                if(s.skip_report)return {};
                s.period=s.cadence.observe(arrival,batch_size);
            }
            if(s.skip_report)return {};
            // The first report has no observed interval. Never invent three
            // distinct measurements from one Host arrival in that case.
            if(s.period && ordinal<batch_size &&
               s.cadence.timeline<=UINT64_MAX-s.period)
                s.cadence.timeline+=s.period;
            else if(!s.period && s.seen_time && ordinal==0 &&
                    s.seen_arrival && arrival>s.last_arrival &&
                    s.cadence.timeline<UINT64_MAX)
                ++s.cadence.timeline; // rebase after a real gap without inventing motion dt
            time=s.cadence.timeline;segment=1;
        }
        if(s.seen_time && segment==s.segment && time<s.last_time)
            return {}; // a late old sample cannot change the high-water mark
        const bool host_gap=s.seen_arrival && arrival>s.last_arrival &&
            arrival-s.last_arrival>250'000'000;
        if(ordinal==0){s.last_arrival=arrival;s.seen_arrival=true;}
        if(s.seen_time && (segment!=s.segment || host_gap ||
                           time-s.last_time>250'000'000)) {
            s.candidate={};
            if(!s.has_bias) {s.status=Status::Uncalibrated;emit(key,s,arrival);}
            else if(s.status==Status::Recalibrating) {
                s.status=Status::Failed;emit(key,s,arrival);
            }
        }
        if(s.seen_time && time==s.last_time && segment==s.segment) return {}; // duplicate timestamp
        s.last_time=time;s.segment=segment;s.seen_time=true;
        const double magnitude=std::hypot(double(rate[0]),double(rate[1]),double(rate[2]));
        if(magnitude>0.2 && (s.status==Status::Uncalibrated || s.status==Status::Collecting ||
                             s.status==Status::Recalibrating || (s.status==Status::Failed&&!s.has_bias))) {
            if(s.status!=Status::Failed){s.status=Status::Failed;s.candidate={};emit(key,s,arrival);}
            if(!s.has_bias)return {rate,false};
        }
        if(s.status==Status::Uncalibrated || (s.status==Status::Failed&&!s.has_bias)) {
            if(magnitude>0.2)return {rate,false};
            s.status=Status::Collecting;s.candidate={};emit(key,s,arrival);
        }
        if(s.status==Status::Collecting || s.status==Status::Recalibrating) {
            auto& c=s.candidate;
                if(!c.count){c.begin=time;if(s.status==Status::Recalibrating){s.request_time=time;s.request_segment=segment;}}
                ++c.count;
                for(unsigned i=0;i<3;++i){c.sum[i]+=rate[i];c.squares[i]+=double(rate[i])*rate[i];}
                const auto required=s.status==Status::Recalibrating?3'000'000'000ULL:10'000'000'000ULL;
                if(time>=c.begin && time-c.begin>=required && c.count>=32) {
                    std::array<double,3> mean{};bool stable=true;
                    for(unsigned i=0;i<3;++i){
                        mean[i]=c.sum[i]/c.count;
                        const double variance=std::max(0.0,c.squares[i]/c.count-mean[i]*mean[i]);
                        if(variance>0.02*0.02)stable=false;
                    }
                    if(stable){s.bias=mean;s.has_bias=true;s.status=Status::Ready;
                        emit(key,s,arrival);return {{},true};}
                    s.status=Status::Failed;c={};emit(key,s,arrival);
                }
                if(s.status==Status::Recalibrating &&
                   (segment!=s.request_segment ||
                    (time>=s.request_time && time-s.request_time>=3'000'000'000ULL))) {
                    s.status=Status::Failed;c={};emit(key,s,arrival);
                }
        }
        if(!s.has_bias)return {rate,false};
        std::array<float,3> corrected{};
        for(unsigned i=0;i<3;++i)corrected[i]=static_cast<float>(double(rate[i])-s.bias[i]);
        return {corrected,false};
    }
    void recalibrate() {
        manual_requested_=true;
        for(auto& [key,s]:states_) {
            s.status=Status::Recalibrating;s.candidate={};
            s.request_time=s.last_time;s.request_segment=s.segment;
            emit(key,s,s.cadence.last_arrival);
        }
    }
    void erase_prefix(const std::array<std::uint64_t,8>& prefix) {
        std::erase_if(states_,[&](const auto& item){
            return std::equal(prefix.begin(),prefix.end(),item.first.parts.begin());});
    }
    void clear() noexcept {states_.clear();events_.clear();manual_requested_=false;}
    void swap(ZeroRateBias& other) noexcept {states_.swap(other.states_);events_.swap(other.events_);std::swap(manual_requested_,other.manual_requested_);}
    std::vector<Event> take_events() {auto result=std::move(events_);events_.clear();return result;}
private:
    struct Candidate {std::uint64_t begin{};std::size_t count{};
        std::array<double,3> sum{},squares{};};
    struct State {Status status{Status::Uncalibrated};bool has_bias{},seen_time{},seen_arrival{},skip_report{},device_clock{};
        std::array<double,3> bias{};Candidate candidate;
        std::uint64_t last_time{},last_arrival{},segment{},period{},request_time{},request_segment{};ArrivalCadence cadence;};
    void emit(const Key& key,const State& s,std::uint64_t arrival) {
        if(events_.size()<128)
            events_.push_back({key,s.status,s.bias,s.candidate.count,arrival,s.has_bias&&s.status==Status::Failed,s.has_bias});
    }
    bool manual_requested_{};
    std::map<Key,State> states_;
    std::vector<Event> events_;
};
} // namespace mapper::core::gyro_calibration
