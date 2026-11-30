#pragma once

#include <cstdint>
#include <array>
#include <optional>
#include <utility>
#include <vector>
#include "contracts/hid_field_identity.h"
#include "contracts/motion_result.h"

namespace mapper::core {

enum class EventKind : std::uint8_t { Keyboard, MouseButton, MouseMotion, Action };

struct OutputEvent {
    EventKind kind{};
    std::uint16_t code{};
    bool pressed{};
    float x{};
    float y{};
};

// Delivery metadata, never part of a device report or player Profile.
struct DigitalDeliveryTarget {
    enum class Kind { Button, Keyboard, MouseButton, Hat };
    Kind kind{};
    std::uint64_t channel{};
    std::optional<HidOutputSelector> hid;
    std::uint8_t hat_mask{}; // one cardinal bit per delivery owner
    auto operator<=>(const DigitalDeliveryTarget&) const = default;
};
struct DigitalDeliveryOwner {
    std::uint64_t owner{}, action{}; // action is nonzero only for a synthetic occurrence
    DigitalDeliveryTarget target;
    bool physical_down{};
    std::uint64_t gesture{}; // shared only by subscribers to the same physical decision
    auto operator<=>(const DigitalDeliveryOwner&) const = default;
};

// A physical sensor measurement after a direct Mapping binding. The host
// clock and an optional source-local measurement clock are separate domains;
// neither is a target device's sample clock. This is transient history, not
// an additional held HID field or a Nintendo report layout.
enum class OutputSampleTimeBasis : std::uint8_t { HostArrival, DeviceClock, Estimated };
struct HidOutputSensorSample {
    HidOutputSelector target;
    std::int32_t micro_si{};
    std::uint64_t timestamp_ns{};
    std::uint64_t host_arrival_ns{};
    std::optional<std::pair<std::uint64_t,std::uint64_t>> measurement_time; // segment, local ns
    std::array<std::uint16_t,7> source_id{};
    std::uint64_t source_instance{};
    std::uint64_t source_report_sequence{};
    std::uint16_t sample_ordinal{};
    double matched_si{}, matched_interval{}; // unquantized aim trajectory, zero interval for legacy/direct sensors
    std::uint64_t motion_id{}, trajectory_segment{};
    OutputSampleTimeBasis time_basis{OutputSampleTimeBasis::HostArrival};
};

// Portable desired output, not a HIDMaestro or virtual-DS4 packet.
struct UnifiedOutputFrame {
    bool digital_ownership_valid{}, reset_digital_leases{};
    std::vector<DigitalDeliveryOwner> digital_owners;
    // A delayed deadline can contain multiple digital transitions. App must
    // deliver these complete states in order before the final state. This is
    // not an additional input sample stream or a device report encoding.
    std::vector<UnifiedOutputFrame> ordered_prefix;
    std::uint64_t sequence{};
    std::uint64_t source_timestamp_ns{};
    bool valid{};
    std::vector<bool> buttons;
    std::vector<std::int16_t> axes;
    std::vector<std::uint8_t> hats;
    // Profile-addressed targets. The legacy numbered vectors remain for
    // existing output adapters; neither limits the other.
    std::vector<HidOutputValue> hid_fields;
    std::vector<HidOutputSensorSample> hid_sensor_samples;
    bool sensor_expiry_barrier{}; // one-shot stale Gyro clear; never merge older sensor history across it
    // Slots whose synthesized IMU must stop replaying earlier measurements.
    std::vector<std::uint16_t> reset_sensor_history_slots;
    std::vector<quaternion_motion::Result> quaternion_motion_samples;
    std::vector<OutputEvent> events;
};

} // namespace mapper::core
