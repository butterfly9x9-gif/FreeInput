#pragma once
#include "output/cadence.h"
#include "input/protocol.h"
#include "contracts/hid_normalization.h"
#include "timing/stream_rate.h"
#include <map>
#include <set>
#include <sstream>

namespace mapper::app {
struct SampleCadenceStatus {
    std::uint64_t instance{},period_ns{};
    std::uint16_t collection{};std::uint8_t report{};
    input::HidSensorReading::Kind kind{};
    bool confirmed{},estimated{};
};
struct SourceCadenceStatus {
    std::uint64_t instance{},report_period_ns{};
    unsigned samples{1};bool confirmed{},remembered{};
    std::string cache_key;
};
struct TimelineCadenceStatus {std::uint64_t period_ns{};bool confirmed{};};
// A held slow state does not add samples. The merged timeline follows its
// fastest established contributing stream, including ordinary report updates.
inline TimelineCadenceStatus merged_timeline_cadence(const std::vector<SourceCadenceStatus>& reports,
                                                     const std::vector<SampleCadenceStatus>& samples) {
    TimelineCadenceStatus result{UINT64_MAX,!reports.empty()};
    for(const auto& r:reports){result.confirmed&=r.confirmed;if(r.report_period_ns)result.period_ns=std::min(result.period_ns,r.report_period_ns);}
    for(const auto& s:samples){result.confirmed&=s.confirmed;if(s.period_ns)result.period_ns=std::min(result.period_ns,s.period_ns);}
    if(result.period_ns==UINT64_MAX)result={};
    return result;
}
inline std::string cadence_cache_key(const input::ProtocolCandidate& c,std::string_view driver,std::string_view child) {
    // A receiver/slot alone cannot prove the identity of its current child.
    if(c.physical_id.empty()||!child.empty()||!c.native_child_id.empty()||c.device_class==input::SourceDeviceClass::SessionLogical)return {};
    const auto& d=c.device.identity;std::ostringstream out;
    out<<"cadence-v1|"<<c.physical_id<<'|'<<driver<<'|'<<int(d.bus)<<'|'<<d.vendor_id<<'|'<<d.product_id<<'|'<<d.version<<'|'<<int(d.interface_number);
    return out.str();
}
class SourceCadence {
    struct Entry {SourceCadenceStatus status;output::CadenceDetector detector;};
    std::map<std::uint64_t,Entry> entries_;
    struct SampleEntry {timing::StreamRate rate;bool estimated{},reconstructed{};};
    std::map<std::tuple<std::uint64_t,std::uint16_t,std::uint8_t,input::HidSensorReading::Kind>,SampleEntry> streams_;
public:
    void clear(){entries_.clear();streams_.clear();}
    void observe_samples(std::uint64_t instance,const input::UnifiedPhysicalInputFrame& prepared,bool reconstructed) {
        for(const auto& r:input::normalize_hid_sensors(prepared)) {
            if(!r.measurement_time)continue;
            auto& stream=streams_[{instance,r.collection_index,r.report_id,r.kind}];
            stream.rate.observe(r.measurement_time->timestamp_ns,r.measurement_time->segment);
            stream.estimated=r.timing!=input::SensorTiming::DeviceClockAnchored;
            stream.reconstructed=reconstructed||!stream.estimated;
        }
    }
    std::vector<SampleCadenceStatus> sample_statuses()const {
        std::vector<SampleCadenceStatus> result;
        for(const auto& [key,s]:streams_){const auto& [instance,collection,report,kind]=key;
            result.push_back({instance,s.rate.period(),collection,report,kind,s.rate.confirmed()&&s.reconstructed,s.estimated});}
        return result;
    }
    void add(std::uint64_t instance,std::string key,const std::map<std::string,std::uint64_t>& memory){
        const auto it=memory.find(key);const auto remembered=key.empty()||it==memory.end()||!output::CadenceDetector::valid(it->second)?0:it->second;
        entries_.emplace(instance,Entry{{instance,remembered,1,false,remembered!=0,std::move(key)},output::CadenceDetector(remembered)});
    }
    void observe(std::uint64_t instance,const input::UnifiedPhysicalInputFrame& f){
        auto it=entries_.find(instance);if(it==entries_.end())return;auto& e=it->second;
        // Measure the effective input stream available to applications. GameInput
        // supplies provider-timestamped updates, not host polling snapshots.
        // This is not a claim about the device's internal USB/sample frequency.
        if(f.provenance.origin!=input::InputOrigin::RawReport &&
           f.provenance.origin!=input::InputOrigin::NativeUpdate)return;
        std::set<std::uint16_t> ordinals;
        for(const auto& time:f.hid_sensor_sample_times)ordinals.insert(time.sample_ordinal);
        e.status.samples=static_cast<unsigned>(std::max<std::size_t>(1,ordinals.empty()?f.sensor_samples.size():ordinals.size()));
        e.detector.observe(f.timestamp_ns);
        e.status.report_period_ns=e.detector.report_period();e.status.confirmed=e.detector.confirmed();e.status.remembered=e.detector.remembered();
    }
    std::vector<SourceCadenceStatus> statuses()const{std::vector<SourceCadenceStatus> r;for(const auto& [id,e]:entries_)r.push_back(e.status);return r;}
    std::uint64_t tick_period()const{
        std::uint64_t period=100'000'000;
        if(entries_.empty())return 2'000'000;
        for(const auto& [id,e]:entries_){
            if(!e.status.report_period_ns)return 2'000'000;
            // Multiple physical members (e.g. Joy-Con Pair) share a clock;
            // their independent reports are not added into a false rate.
            period=std::min(period,e.status.report_period_ns);
        }
        return std::clamp<std::uint64_t>(period,40'000,100'000'000);
    }
};
}
