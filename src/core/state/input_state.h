#pragma once
#include "core/profile/types.h"

namespace mapper::core {
bool valid_physical_frame(const input::UnifiedPhysicalInputFrame&, bool consumer_timing = false) noexcept;
struct TouchActionState {
    touch::MotionTracker tracker;
    std::optional<std::uint64_t> contact;
    double value{}, residual{};
};
struct ChannelState {
    bool valid{}, previous_valid{};
    std::int32_t value{}, previous{};
    bool pressed{}, released{}, held{}, changed{};
};
// Views derived from the same HID field stream used by Basic Mapping.
// The collection index is a stable per-description sensor/contact instance;
// it is never a device brand or a fixed gamepad channel.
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
struct SourceState {
    input::UnifiedPhysicalInputFrame current;
    std::optional<input::UnifiedPhysicalInputFrame> previous;
    // Present only after Core's one shared calibration pass for this report.
    std::optional<std::vector<HidSensorReading>> calibrated_sensor_readings;
    std::optional<std::vector<input::SensorSample>> calibrated_legacy_samples;
    // Set only by Core's ordered batch consumer, never by an Input producer.
    bool consumer_sample_timing{};
    // Per-source touch ownership. Native IDs survive slot swaps; devices
    // without IDs use stable slot order for a simultaneous first contact.
    std::map<std::uint64_t,std::uint64_t> touch_birth;
    std::map<BindingId,TouchActionState> touch_actions;
    std::map<BindingId,bool> touch_click_held;
    std::map<BindingId,std::optional<TouchZone>> touch_click_zone;
    ChannelState channel(SourceKind, std::size_t) const noexcept;
    ChannelState channel(const SourceReference&) const;
    ChannelState digital_channel(const SourceReference&) const;
    std::vector<std::optional<std::int64_t>> hid_values;
    std::vector<std::int64_t> hid_previous_values;
    std::vector<std::uint64_t> hid_updated_sequence;
    std::optional<std::size_t> field_index(const HidFieldSelector&) const noexcept;
    std::vector<HidSensorReading> sensor_readings(
        std::optional<std::uint16_t> gyro_occurrence={},
        std::optional<std::uint16_t> accel_occurrence={}) const;
    std::vector<HidSensorReading> processed_sensor_readings(
        std::optional<std::uint16_t> gyro_occurrence={},
        std::optional<std::uint16_t> accel_occurrence={}) const;
    std::vector<HidTouchReading> touch_readings() const;
};
class InputState {
public:
    SourceState& update(const SourceKey&, const input::UnifiedPhysicalInputFrame&, bool continuation = false, bool consumer_timing = false);
    const SourceState* find(const SourceKey&) const noexcept;
    void erase(const SourceKey&);
    void clear() noexcept;
    const std::map<SourceKey, SourceState>& sources() const noexcept { return sources_; }
    void expire_touch_actions(std::uint64_t now) noexcept {for(auto& [key,source]:sources_)if(now>source.current.timestamp_ns && now-source.current.timestamp_ns>=250000000)source.touch_actions.clear();}
    void clear_touch_actions() noexcept {for(auto& [key,source]:sources_)source.touch_actions.clear();}
    void swap(InputState& other) noexcept { sources_.swap(other.sources_); }
private:
    std::map<SourceKey, SourceState> sources_;
};

} // namespace mapper::core
