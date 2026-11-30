#pragma once

#include "contracts/hid_semantics.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <optional>
#include <memory>
#include <string>
#include <vector>

namespace mapper::input {

enum class Bus : std::uint8_t { Unknown, Usb, Bluetooth, Other };

// Protocol-facing identity. A Windows path or USB host handle is a locator,
// never part of the device's protocol identity.
struct DeviceIdentity {
    std::uint16_t vendor_id{};
    std::uint16_t product_id{};
    std::uint16_t version{};
    std::uint16_t usage_page{};
    std::uint16_t usage{};
    std::uint8_t interface_number{};
    Bus bus{Bus::Unknown};
};

struct DeviceCapabilities {
    std::size_t button_count{};
    std::size_t axis_count{};
    std::size_t hat_count{};
    bool gyro{};
    bool accel{};
    std::size_t touch_contacts{};
    bool battery{};
    bool rumble{};
    // Public control command 2 accepts low/high motor bytes on this protocol.
    // Generic rumble presence alone does not imply this Mapper feedback route.
    bool feedback_low_high{};
    bool led{};
};

enum class BatteryPowerState : std::uint8_t { Unknown, Discharging, Charging, Charged, Wired };
struct BatteryState {
    bool valid{};
    BatteryPowerState power{BatteryPowerState::Unknown};
    float level{}; // normalized [0,1] when valid and known
};

struct TouchContact {
    bool active{};
    float x{};
    float y{};
    float pressure{};
    bool has_contact_id{}; // default false preserves existing frontends
    std::uint32_t contact_id{}; // protocol's native ID, not the vector slot
};

enum class SensorTiming : std::uint8_t { Unspecified, DeviceClockAnchored, ArrivalEstimated };

// Measurement time in one sensor's own clock segment, NOT host-monotonic time.
// SensorTiming identifies a device-derived clock or an explicitly estimated
// sampling clock. Estimated time is never proof of physical sample timestamps.
// Only differences within the same source/session/timing-basis/segment are meaningful.
// A segment change requires consumers to initialize again, without an impulse.
struct SensorMeasurementTime {
    std::uint64_t timestamp_ns{};
    std::uint64_t segment{}; // nonzero; session-local, not a device/global identity
};

// Source facts, not a Mapper/output clock. Provider snapshots may be polled
// even when their underlying update ID has not changed.
enum class InputOrigin : std::uint8_t { RawReport, NativeUpdate, PolledSnapshot };
struct InputProvenance {
    InputOrigin origin{InputOrigin::RawReport};
    bool has_provider_update_id{};
    std::uint64_t provider_update_id{}; // optional opaque counter, may wrap
};

// Ordered sensor samples carried by a physical input report. Explicit source
// provenance survives optional multi-device composition; the single-device
// Runtime stamps these fields from the actual report before publication.
// timestamp_ns / source_arrival_timestamp_ns use frame's host-monotonic clock;
// measurement_time below explicitly names a separate, sensor-local time domain.
struct SensorSample {
    std::uint64_t timestamp_ns{};
    DeviceIdentity source_identity{};
    std::uint64_t source_report_sequence{};
    std::uint64_t source_arrival_timestamp_ns{};
    // Standardized controller body frame, independent of the vendor's sensor
    // mounting: right-handed +X right, +Y up, +Z toward the player. Gyro uses
    // the right-hand positive rotation in rad/s. Accel is specific force in
    // m/s^2; level rest is approximately (0,+9.80665,0). Protocol adapters
    // own any fixed axis permutation/sign change. Raw report integers remain
    // in their original HID/vendor fields and are never overwritten here.
    std::array<float, 3> gyro{};
    std::array<float, 3> accel{};
    InputProvenance provenance{};
    SensorTiming timing{SensorTiming::Unspecified};
    // Raw device sensor tick, only when the protocol actually supplies one.
    // Its width and unit are protocol facts; never compare it with host time.
    std::optional<std::uint32_t> raw_device_tick;
    std::uint8_t raw_device_tick_bits{};
    // Optional independent interval clock, with an explicit non-Unspecified
    // timing basis. Default absence preserves old producers and their host dt.
    // Never subtract this from arrival time or compare across physical sources.
    std::optional<SensorMeasurementTime> measurement_time;
};

// Timing for one declared HID sensor collection and report sample. Values
// remain in hid_report_fields; this is not a second sensor-value channel.
// Host and device/estimated clocks must never be subtracted from each other.
struct HidSensorSampleTime {
    std::uint16_t collection_index{UINT16_MAX};
    std::uint16_t sample_ordinal{};
    std::uint64_t timestamp_ns{};
    std::uint64_t source_arrival_timestamp_ns{};
    SensorTiming timing{SensorTiming::Unspecified};
    std::optional<SensorMeasurementTime> measurement_time;
};

// One value from the current HID report, before joystick normalization. The
// descriptor identity/range stays with the value so consumers need not retain
// a platform HID handle. Relative values are deltas, never persistent axes.
// raw_bits is available for bit-descriptor and native HidP report frontends;
// other producers may supply only the exact logical value.
struct HidReportFieldValue {
    std::uint32_t field_index{};
    std::uint16_t usage_page{};
    std::uint16_t usage{};
    std::uint16_t usage_min{};
    std::uint16_t usage_max{};
    std::uint8_t report_id{};
    std::uint8_t bit_size{};
    std::int64_t logical_min{};
    std::int64_t logical_max{};
    std::int64_t logical_value{};
    std::uint32_t raw_bits{};
    bool has_raw_bits{};
    bool relative{};
    bool variable{};
    bool has_null{};
    // A report may contain repeated samples of the same declared field.
    // The ordinal is per report, never a fabricated device timestamp.
    std::uint16_t sample_ordinal{};
    bool valid{true};
    // Private protocols can retain calibrated SI values alongside the exact
    // wire logical value. This is not an HID Unit claim about the raw report.
    enum class EngineeringUnit : std::uint8_t { None, RadiansPerSecond, MetersPerSecondSquared, Normalized };
    std::optional<double> engineering_value;
    EngineeringUnit engineering_unit{EngineeringUnit::None};
    // Present only when a private protocol deliberately projects a different
    // logical value (e.g. a digital trigger fallback). Never inferred for HID.
    std::optional<std::int64_t> protocol_value_before_projection;
};

// Numbered physical channels; no SDL Gamepad or controller-model semantics.
// Axis values are signed normalized [-32768,32767]; hats use the four-bit
// up/right/down/left mask. Gyro is rad/s, accel is m/s^2, touch is [0,1].
// Host timestamps are monotonic nanoseconds from the same platform clock;
// optional SensorSample::measurement_time explicitly uses a separate domain.
struct UnifiedPhysicalInputFrame {
    DeviceIdentity identity{};
    DeviceCapabilities capabilities{};
    std::uint64_t timestamp_ns{};
    std::uint64_t sequence{};
    std::uint64_t sensor_timestamp_ns{};
    bool valid{};
    std::vector<bool> buttons;
    std::vector<std::int16_t> axes;
    std::vector<std::uint8_t> hats;
    // Immutable, session-owned HID-semantic declaration. For native HID this
    // comes from the actual descriptor/HidP metadata; private protocols may
    // declare an equivalent logical device without producing a fake wire report.
    std::shared_ptr<const HidInputDescription> hid_description;
    // Values from this report only; normalized controls above remain complete
    // state snapshots for existing Core consumers. Unknown vendor usages and
    // relative values remain observable without inventing a Gamepad layout.
    std::vector<HidReportFieldValue> hid_report_fields;
    std::vector<HidSensorSampleTime> hid_sensor_sample_times;
    std::array<float, 3> gyro{};
    std::array<float, 3> accel{};
    // Chronological batch from this one raw report. gyro/accel above retain
    // the latest state for consumers that only need a snapshot.
    std::vector<SensorSample> sensor_samples;
    std::vector<TouchContact> touch;
    BatteryState battery{};
    InputProvenance provenance{}; // default retains the existing HID semantics
};

} // namespace mapper::input
