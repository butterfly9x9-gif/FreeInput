#pragma once
#include "output/cadence.h"
#include "input/protocol.h"
#include <map>
#include <set>
#include <sstream>

namespace mapper::app {
struct SourceCadenceStatus {
    std::uint64_t instance{},report_period_ns{};
    unsigned samples{1};bool confirmed{},remembered{};
    std::string cache_key;
};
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
public:
    void clear(){entries_.clear();}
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
            period=std::min(period,e.status.report_period_ns/std::max(1u,e.status.samples));
        }
        return std::clamp<std::uint64_t>(period,40'000,100'000'000);
    }
};
}
