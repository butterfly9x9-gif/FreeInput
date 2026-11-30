#pragma once
#include "core/core.h"
#include <algorithm>
namespace mapper::core {
// Stateless SI transport: no calibration, integration, synthesis or shaping.
inline std::vector<quaternion_motion::Result> raw_imu_samples(
    const RawImuConfig& config,const SourceKey& key,const SourceState& source) {
    std::vector<quaternion_motion::Result> out;
    const auto gi=source.field_index(config.gyro_field),ai=source.field_index(config.accel_field);
    if(!gi || !ai || !source.current.hid_description)return out;
    const auto& gf=source.current.hid_description->fields[*gi];
    const auto& af=source.current.hid_description->fields[*ai];
    const auto readings=source.sensor_readings(config.gyro_field.occurrence,config.accel_field.occurrence);
    for(const auto& g:readings) {
        if(g.kind!=HidSensorReading::Kind::Gyro || g.collection_index!=gf.link_collection || g.report_id!=gf.report_id ||
            !std::all_of(g.present.begin(),g.present.end(),[](bool x){return x;}))continue;
        for(const auto& a:readings) {
            if(a.kind!=HidSensorReading::Kind::Accel || a.collection_index!=af.link_collection || a.report_id!=af.report_id ||
               a.sample_ordinal!=g.sample_ordinal || a.timing!=g.timing ||
               bool(a.measurement_time)!=bool(g.measurement_time) ||
               !std::all_of(a.present.begin(),a.present.end(),[](bool x){return x;}))continue;
            if(g.measurement_time && (g.measurement_time->segment!=a.measurement_time->segment ||
                g.measurement_time->timestamp_ns!=a.measurement_time->timestamp_ns))continue;
            quaternion_motion::Result r;const auto& id=key.identity;
            r.source_id={id.vendor_id,id.product_id,id.version,id.usage_page,id.usage,id.interface_number,static_cast<std::uint16_t>(id.bus)};
            r.source_instance=key.instance;r.motion_id=config.id;r.has_imu=true;
            r.imu={{g.si[0],g.si[1],g.si[2]},{a.si[0],a.si[1],a.si[2]}};
            r.timestamp_ns=g.measurement_time?g.measurement_time->timestamp_ns:g.timestamp_ns;
            r.clock_segment=g.measurement_time?g.measurement_time->segment:0;
            r.time_basis=g.timing==input::SensorTiming::DeviceClockAnchored?quaternion_motion::TimeBasis::DeviceMeasurement:quaternion_motion::TimeBasis::ArrivalEstimated;
            r.host_arrival_ns=g.source_arrival_timestamp_ns;r.source_report_sequence=source.current.sequence;
            r.sample_ordinal=g.sample_ordinal;out.push_back(r);break;
        }
    }
    std::stable_sort(out.begin(),out.end(),[](const auto& a,const auto& b){return a.sample_ordinal<b.sample_ordinal;});
    return out;
}
}
