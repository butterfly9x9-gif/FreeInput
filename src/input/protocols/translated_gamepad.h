#pragma once
#include "input/protocol.h"
#include "input/standard_hid_output.h"
#include "input/hid_sensor_encoding.h"
#include <algorithm>
#include <array>
#include <limits>

namespace mapper::input::protocols::translated {
// Shared serialization only. Vendor framing, model identification and scale
// decisions stay in the individual protocol. No mapping or platform dependency.
inline std::shared_ptr<const HidInputDescription> description(
    std::span<const char* const> buttons,std::span<const char* const> axes,bool sensors,
    unsigned raw_bytes) {
    auto d=numbered_controls_description(buttons.size(),axes.size(),1);
    d->semantic_extension_version=1;
    for(auto& f:d->fields) {
        if(f.kind==HidFieldKind::Button)f.editor_semantic=buttons[f.control_index];
        if(f.kind==HidFieldKind::Axis)f.editor_semantic=axes[f.control_index];
        if(f.kind==HidFieldKind::Hat)f.editor_semantic="dpad_hat";
    }
    if(sensors) {
        d->collections.push_back({0x20,0x76,UINT16_MAX,0,1});
        d->collections.push_back({0x20,0x73,UINT16_MAX,0,1});
        for(unsigned kind=0;kind<2;++kind)for(unsigned axis=0;axis<3;++axis) {
            HidInputField f;f.address=HidFieldAddress::Logical;f.report_id=1;f.variable=true;
            f.usage_page=0x20;f.usage=f.usage_min=f.usage_max=std::uint16_t((kind?0x453:0x457)+axis);
            f.link_collection=std::uint16_t(kind+1);f.bit_size=32;
            f.logical_min=-2147483647;f.physical_min=f.logical_min;
            f.logical_max=2147483647;f.physical_max=f.logical_max;
            f.has_null=true;f.unit=kind?0xE011:0xF012;f.unit_exponent=-6;
            d->fields.push_back(f);
        }
    }
    // Exact private bytes remain available as vendor-defined HID items, not
    // incorrectly labeled as calibrated sensors. Includes unknown/reserved data.
    for(unsigned i=0;i<raw_bytes;++i) {
        HidInputField f;f.address=HidFieldAddress::Logical;f.report_id=1;f.variable=true;
        f.usage_page=0xff00;f.usage=f.usage_min=f.usage_max=std::uint16_t(0x100+i);
        f.link_collection=0;f.bit_size=8;f.logical_max=255;d->fields.push_back(f);
    }
    return d;
}
inline bool publish(UnifiedPhysicalInputFrame& f,std::span<const std::uint8_t> raw) {
    const auto& d=*f.hid_description;
    f.hid_report_fields.clear();f.hid_sensor_sample_times.clear();
    for(std::uint32_t i=0;i<d.fields.size();++i) {
        const auto& a=d.fields[i];HidReportFieldValue v;
        v.field_index=i;v.usage_page=a.usage_page;v.usage=a.usage;
        v.usage_min=a.usage_min;v.usage_max=a.usage_max;v.report_id=a.report_id;
        v.bit_size=a.bit_size;v.logical_min=a.logical_min;v.logical_max=a.logical_max;
        v.variable=true;v.has_null=a.has_null;
        if(a.kind==HidFieldKind::Button)v.logical_value=f.buttons[a.control_index];
        else if(a.kind==HidFieldKind::Axis)v.logical_value=f.axes[a.control_index];
        else if(a.kind==HidFieldKind::Hat) {
            constexpr unsigned hats[]{8,0,2,1,4,8,3,8,6,7,8,8,5,8,8,8};
            v.logical_value=hats[f.hats[0]&15];
        } else if(a.usage_page==0x20) {
            if(f.sensor_samples.empty())v.logical_value=INT32_MIN;
            else {
                const auto value=hid_sensor_micro_units(a.usage>=0x457?f.gyro[a.usage-0x457]:f.accel[a.usage-0x453]);
                if(!value)return false;v.logical_value=*value;
            }
        } else {const auto offset=a.usage-0x100;if(offset>=raw.size())return false;v.logical_value=raw[offset];}
        v.valid=v.logical_value>=a.logical_min && v.logical_value<=a.logical_max;
        v.raw_bits=static_cast<std::uint32_t>(v.logical_value);v.has_raw_bits=true;
        f.hid_report_fields.push_back(v);
    }
    if(!f.sensor_samples.empty())for(std::uint16_t c:{1,2}) {
        const auto& s=f.sensor_samples.front();
        f.hid_sensor_sample_times.push_back({c,0,s.timestamp_ns,s.source_arrival_timestamp_ns,s.timing,s.measurement_time});
    }
    return true;
}
// There is no device timestamp in these protocols. Preserve source-arrival
// intervals explicitly as estimated; never fabricate a fixed hardware rate.
class ArrivalClock {
    std::uint64_t last_{},segment_{1};
public:
    void sample(UnifiedPhysicalInputFrame& f,RawReport r) {
        if(last_ && (r.arrival_timestamp_ns<=last_ || r.arrival_timestamp_ns-last_>250'000'000))++segment_;
        last_=r.arrival_timestamp_ns;SensorSample s;
        s.timestamp_ns=s.source_arrival_timestamp_ns=r.arrival_timestamp_ns;
        s.source_identity=f.identity;s.source_report_sequence=r.sequence;
        s.gyro=f.gyro;s.accel=f.accel;s.timing=SensorTiming::ArrivalEstimated;
        s.measurement_time=SensorMeasurementTime{r.arrival_timestamp_ns,segment_};
        f.sensor_samples={s};f.sensor_timestamp_ns=s.timestamp_ns;
    }
};
inline std::int16_t le(std::span<const std::uint8_t> b,unsigned i){return static_cast<std::int16_t>(b[i]|(unsigned(b[i+1])<<8));}
inline std::int16_t be(std::span<const std::uint8_t> b,unsigned i){return static_cast<std::int16_t>((unsigned(b[i])<<8)|b[i+1]);}
inline std::int16_t inverse(std::int16_t v){return static_cast<std::int16_t>(std::clamp(-int(v),-32768,32767));}
inline std::int16_t stick8(unsigned v){return static_cast<std::int16_t>(v<=127?(int(v)-127)*32768/127:(int(v)-127)*32767/128);}
inline std::int16_t trigger8(unsigned v){return static_cast<std::int16_t>(v*257-32768);}
inline constexpr const char* axes[]{"left_stick_x","left_stick_y","right_stick_x","right_stick_y","LT_analog","RT_analog"};
}
