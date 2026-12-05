#pragma once
#include "input/sample_timeline.h"

namespace mapper::app {
// UI consumer of the same standard normalization and timing policy as mapping.
// This projection is private to the preview; it never changes input or FreeHid.
class StandardMotionPreview {
    input::SensorSampleStream<unsigned> timeline_;
    std::array<float,3> accel_{};
    bool has_accel_{};
public:
    void reset() { timeline_.clear(); accel_={}; has_accel_=false; }
    std::vector<input::SensorSample> consume(const input::UnifiedPhysicalInputFrame& frame) {
        std::vector<input::SensorSample> result;
        for(const auto& report:timeline_.ready_reports(frame,0)) {
            for(const auto& step:timeline_.split_steps(report,0)) {
                const auto readings=input::normalize_hid_sensors(step.frame);
                // Use the first complete sensor of each kind for this device's
                // preview. Mapping retains independent collection selection.
                const input::HidSensorReading* gyro=nullptr;
                bool got_accel=false;
                for(const auto& r:readings) {
                    if(!std::all_of(r.present.begin(),r.present.end(),[](bool p){return p;}))continue;
                    if(r.kind==input::HidSensorReading::Kind::Accel && !got_accel){accel_=r.si;has_accel_=got_accel=true;}
                    if(r.kind==input::HidSensorReading::Kind::Gyro && !gyro)gyro=&r;
                }
                if(!gyro)continue;
                input::SensorSample s;
                s.gyro=gyro->si;
                if(has_accel_)s.accel=accel_;
                s.timestamp_ns=gyro->timestamp_ns;
                s.source_identity=report.identity;
                s.source_report_sequence=report.sequence;
                s.source_arrival_timestamp_ns=report.timestamp_ns;
                s.measurement_time=gyro->measurement_time;s.timing=gyro->timing;
                result.push_back(s);
            }
        }
        return result;
    }
};
inline bool has_standard_gyro(const input::UnifiedPhysicalInputFrame& frame) noexcept {
    try {
        const auto readings=input::normalize_hid_sensors(frame);
        return std::any_of(readings.begin(),readings.end(),[](const auto& r){
            return r.kind==input::HidSensorReading::Kind::Gyro &&
                std::all_of(r.present.begin(),r.present.end(),[](bool p){return p;});
        });
    }catch(...){return false;}
}
}
