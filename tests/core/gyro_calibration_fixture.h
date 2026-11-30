#pragma once

#include "core/core.h"
#include <algorithm>
#include <cstdint>
#include <set>
#include <stdexcept>

namespace mapper::test {
// Drive the production Core input and calibration state machine. The caller
// supplies a stationary frame with the same source/IMU identity as the motion
// under test; this helper never seeds a bias or forces Ready.
template<class MakeStationary>
void calibrate_stationary(core::CoreProcessor& processor, MakeStationary make,
                          std::uint64_t first_sequence, std::uint64_t first_time_ns,
                          std::uint64_t interval_ns, std::uint64_t instance=0,
                          bool preserve_arrival_timing=false) {
    if(!interval_ns)throw std::invalid_argument("calibration fixture interval must be positive");
    const std::uint64_t steps=(10'000'000'000ULL + interval_ns - 1) / interval_ns;
    auto frame=make(first_sequence,first_time_ns);
    if(frame.sensor_samples.empty())throw std::invalid_argument("calibration fixture needs a sensor sample");
    if(preserve_arrival_timing) {
        for(std::uint64_t i=0;i<=steps;++i)
            processor.process(make(first_sequence+i,first_time_ns+i*interval_ns),instance);
    } else {
    frame.sequence=0;frame.timestamp_ns=0;frame.sensor_timestamp_ns=0;
    frame.sensor_samples.clear();
    for(std::uint64_t i=0;i<=steps;++i) {
        auto next=make(first_sequence,first_time_ns+i*interval_ns);
        for(auto sample:next.sensor_samples) {
            sample.source_report_sequence=0;
            sample.source_arrival_timestamp_ns=0;
            sample.timestamp_ns=0;
            sample.timing=input::SensorTiming::DeviceClockAnchored;
            if(!sample.measurement_time)
                sample.measurement_time=input::SensorMeasurementTime{first_time_ns+i*interval_ns,99};
            frame.sensor_samples.push_back(sample);
        }
    }
    processor.process(frame,instance);
    }
    bool ready=false;
    for(const auto& event:processor.take_calibration_events())
        ready|=event.status==core::gyro_calibration::Status::Ready;
    if(!ready)throw std::runtime_error("stationary Core calibration fixture did not reach Ready");
}

// A replay often starts mid-motion and has no captured stationary second.
// Prime only its Core consumer with one standards-based HID report containing
// 1001 distinct, stationary measurement samples. The original Input frame and
// its raw HID assertions remain untouched.
inline void calibrate_hid_replay(core::CoreProcessor& processor,
                                 const input::UnifiedPhysicalInputFrame& example,
                                 std::uint64_t instance=0) {
    if(!example.hid_description)
        throw std::invalid_argument("HID replay calibration needs a descriptor");
    auto quiet=example;
    quiet.sequence=0;quiet.timestamp_ns=0;quiet.sensor_timestamp_ns=0;
    quiet.buttons.assign(quiet.buttons.size(),false);
    quiet.axes.assign(quiet.axes.size(),0);
    quiet.sensor_samples.clear();
    if(!example.sensor_samples.empty()) {
        auto physical=example.sensor_samples.front();
        physical.gyro={0,0,0};physical.timestamp_ns=0;
        physical.source_arrival_timestamp_ns=0;physical.source_report_sequence=0;
        physical.timing=input::SensorTiming::DeviceClockAnchored;
        physical.measurement_time=input::SensorMeasurementTime{0,99};
        quiet.sensor_samples.push_back(physical);
    }
    quiet.hid_report_fields.clear();quiet.hid_sensor_sample_times.clear();
    std::set<std::uint16_t> collections;
    for(const auto& value:example.hid_report_fields)
        if(value.valid && value.usage_page==0x20 &&
           value.usage>=0x457 && value.usage<=0x459)
            collections.insert(example.hid_description->fields[value.field_index].link_collection);
    if(collections.empty() || collections.contains(UINT16_MAX))
        throw std::invalid_argument("HID replay has no calibratable Gyro collection");
    for(unsigned ordinal=0;ordinal<=1000;++ordinal) {
        for(const auto& value:example.hid_report_fields) {
            if(!value.valid || value.usage_page!=0x20 ||
               !((value.usage>=0x457 && value.usage<=0x459) ||
                 (value.usage>=0x453 && value.usage<=0x455)))continue;
            auto sample=value;sample.sample_ordinal=ordinal;
            if(value.usage>=0x457 && value.usage<=0x459) {
                sample.logical_value=0;
                if(sample.engineering_value)sample.engineering_value=0;
            }
            quiet.hid_report_fields.push_back(sample);
        }
        for(auto collection:collections) {
            input::HidSensorSampleTime stamp{};
            stamp.collection_index=collection;stamp.sample_ordinal=ordinal;
            stamp.timing=input::SensorTiming::DeviceClockAnchored;
            stamp.measurement_time=input::SensorMeasurementTime{
                std::uint64_t(ordinal)*10'000'000,99};
            quiet.hid_sensor_sample_times.push_back(stamp);
        }
    }
    processor.process(quiet,instance);
    bool ready=false;
    for(const auto& event:processor.take_calibration_events())
        ready|=event.status==core::gyro_calibration::Status::Ready;
    if(!ready)throw std::runtime_error("HID replay Core calibration did not reach Ready");
}
inline void calibrate_legacy_replay(core::CoreProcessor& processor,
                                    const input::UnifiedPhysicalInputFrame& example,
                                    std::uint64_t instance=0) {
    if(example.sensor_samples.empty())
        throw std::invalid_argument("legacy replay calibration needs an IMU sample");
    auto quiet=example;
    quiet.sequence=0;quiet.timestamp_ns=0;quiet.sensor_timestamp_ns=0;
    quiet.buttons.assign(quiet.buttons.size(),false);
    quiet.axes.assign(quiet.axes.size(),0);
    quiet.hid_description.reset();quiet.hid_report_fields.clear();
    quiet.hid_sensor_sample_times.clear();quiet.sensor_samples.clear();
    for(unsigned ordinal=0;ordinal<=1000;++ordinal) {
        auto sample=example.sensor_samples.front();
        sample.gyro={0,0,0};sample.timestamp_ns=0;
        sample.source_arrival_timestamp_ns=0;sample.source_report_sequence=0;
        sample.timing=input::SensorTiming::DeviceClockAnchored;
        sample.measurement_time=input::SensorMeasurementTime{
            std::uint64_t(ordinal)*10'000'000,99};
        quiet.sensor_samples.push_back(sample);
    }
    processor.process(quiet,instance);
    bool ready=false;
    for(const auto& event:processor.take_calibration_events())
        ready|=event.status==core::gyro_calibration::Status::Ready;
    if(!ready)throw std::runtime_error("legacy replay Core calibration did not reach Ready");
}
} // namespace mapper::test
