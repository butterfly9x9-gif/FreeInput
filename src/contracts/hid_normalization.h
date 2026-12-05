#pragma once
#include "contracts/physical_frame.h"
#include "contracts/hid_units.h"
#include <iterator>

namespace mapper::input {
// Standard field normalization, independent of private protocols and mapping.
struct HidSensorReading {
    enum class Kind : std::uint8_t { Gyro, Accel };
    Kind kind{Kind::Gyro};
    std::uint16_t collection_index{UINT16_MAX};
    std::uint8_t report_id{};
    std::uint16_t sample_ordinal{};
    std::uint16_t occurrence{};
    std::array<std::int64_t,3> logical{};
    std::array<float,3> si{};
    std::array<bool,3> present{};
    std::uint64_t timestamp_ns{};
    std::uint64_t source_arrival_timestamp_ns{};
    input::SensorTiming timing{input::SensorTiming::Unspecified};
    std::optional<input::SensorMeasurementTime> measurement_time;
};
struct HidTouchReading {
    std::uint16_t collection_index{UINT16_MAX};
    std::uint32_t contact_id{};
    bool has_contact_id{}, active{};
    std::optional<double> x, y; // normalized from declared ranges, never invented pressure
};
inline std::vector<HidSensorReading> normalize_hid_sensors(
    const UnifiedPhysicalInputFrame& current,
    std::optional<std::uint16_t> gyro_occurrence={},
    std::optional<std::uint16_t> accel_occurrence={}) {
    std::vector<HidSensorReading> readings;
    if(!current.hid_description) return readings;
    readings.reserve(4); // ordinary gyro+accel pairs need one allocation
    const auto& description=*current.hid_description;
    for(const auto& value:current.hid_report_fields) {
        if(!value.valid || value.usage_page!=0x20 || value.field_index>=description.fields.size()) continue;
        const bool gyro=value.usage>=0x457 && value.usage<=0x459;
        const bool accel=value.usage>=0x453 && value.usage<=0x455;
        if(!gyro && !accel) continue;
        const auto& field=description.fields[value.field_index];
        if(field.relative || !field.variable) continue;
        const auto converted=hid_quantity_si(field,value.logical_value,gyro?HidQuantity::AngularVelocity:HidQuantity::Acceleration);
        if(!converted || !std::isfinite(*converted)) continue;
        const auto kind=gyro?HidSensorReading::Kind::Gyro:HidSensorReading::Kind::Accel;
        std::uint16_t occurrence=0;
        for(std::size_t i=0;i<value.field_index;++i) {
            const auto& earlier=description.fields[i];
            if(earlier.usage_page==field.usage_page && earlier.usage==field.usage &&
               earlier.link_collection==field.link_collection && earlier.report_id==field.report_id)
                ++occurrence;
        }
        if(field.report_count>1)occurrence/=field.report_count;
        if(const auto selected=gyro?gyro_occurrence:accel_occurrence;
           selected && occurrence!=*selected)continue;
        auto found=std::find_if(readings.begin(),readings.end(),[&](const auto& r){
            return r.kind==kind && r.collection_index==field.link_collection &&
                r.report_id==field.report_id && r.sample_ordinal==value.sample_ordinal &&
                r.occurrence==occurrence;
        });
        if(found==readings.end()) {
            HidSensorReading reading{};
            reading.kind=kind;reading.collection_index=field.link_collection;
            reading.report_id=field.report_id;reading.sample_ordinal=value.sample_ordinal;
            reading.occurrence=occurrence;
            reading.timestamp_ns=current.timestamp_ns;
            reading.source_arrival_timestamp_ns=current.timestamp_ns;
            for(const auto& stamp:current.hid_sensor_sample_times)
                if(stamp.collection_index==field.link_collection &&
                   stamp.sample_ordinal==value.sample_ordinal) {
                    reading.timestamp_ns=stamp.timestamp_ns;
                    reading.source_arrival_timestamp_ns=stamp.source_arrival_timestamp_ns;
                    reading.timing=stamp.timing;
                    reading.measurement_time=stamp.measurement_time;
                    break;
                }
            readings.push_back(reading);found=std::prev(readings.end());
        }
        const auto axis=static_cast<unsigned>(value.usage-(gyro?0x457:0x453));
        found->logical[axis]=value.logical_value;
        found->si[axis]=*converted;
        found->present[axis]=true;
    }
    return readings;
}


inline std::uint16_t hid_finger_collection(const input::HidInputDescription& description,
                                std::uint16_t node) noexcept {
    std::size_t depth{};
    std::uint16_t pad=UINT16_MAX;
    while(node<description.collections.size() && depth++<description.collections.size()) {
        const auto& collection=description.collections[node];
        if(collection.usage_page==0x0d && collection.usage==0x22) return node;
        // Single-contact digitizers may put Tip Switch and coordinates in the
        // Application collection directly rather than a Finger collection.
        if(collection.usage_page==0x0d && (collection.usage==4||collection.usage==5))pad=node;
        node=collection.parent;
    }
    return pad;
}

inline std::vector<HidTouchReading> normalize_hid_touch(const UnifiedPhysicalInputFrame& current) {
    std::vector<HidTouchReading> readings;
    if(!current.hid_description) return readings;
    const auto& description=*current.hid_description;
    for(const auto& value:current.hid_report_fields) {
        if(!value.valid || value.field_index>=description.fields.size()) continue;
        const auto& field=description.fields[value.field_index];
        const auto collection=hid_finger_collection(description,field.link_collection);
        if(collection==UINT16_MAX || field.relative) continue;
        if(!((value.usage_page==0x0d && (value.usage==0x42 || value.usage==0x51)) ||
             (value.usage_page==0x01 && (value.usage==0x30 || value.usage==0x31)))) continue;
        auto found=std::find_if(readings.begin(),readings.end(),[&](const auto& r){
            return r.collection_index==collection;
        });
        if(found==readings.end()) {
            readings.push_back({});found=std::prev(readings.end());
            found->collection_index=collection;
        }
        if(value.usage_page==0x0d && value.usage==0x42) found->active=value.logical_value!=0;
        else if(value.usage_page==0x0d && value.usage==0x51) {
            found->has_contact_id=true;found->contact_id=static_cast<std::uint32_t>(value.logical_value);
        } else if(value.usage_page==0x01 && (value.usage==0x30 || value.usage==0x31)) {
            std::optional<double> coordinate;
            // Digitizer X/Y are standard HID logical coordinates. Physical
            // bounds (when supplied) describe real-world extent, not a
            // second normalization range. Private normalized companions must
            // not override the declared Input item.
            if(field.logical_max>field.logical_min)
                coordinate=double(value.logical_value-field.logical_min)/
                    double(field.logical_max-field.logical_min);
            if(coordinate) {
                coordinate=std::clamp(*coordinate,0.0,1.0);
                (value.usage==0x30?found->x:found->y)=coordinate;
            }
        }
    }
    return readings;
}

}
