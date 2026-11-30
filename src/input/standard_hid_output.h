#pragma once

#include "input/input.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace mapper::input {

std::shared_ptr<HidInputDescription> numbered_controls_description(std::size_t buttons,std::size_t axes,std::size_t hats);

// Portable, opt-in byte view of one Input session. The descriptor and report
// are ordinary HID 1.11 bytes; the sideband is explicitly NOT a HID report.
// No OS device, platform handle, Core object or output scheduler is involved.
struct StandardHidInput {
    std::shared_ptr<const std::vector<std::uint8_t>> report_descriptor;
    std::vector<std::uint8_t> input_report;
    HidInputDescription::Origin description_origin{HidInputDescription::Origin::ProtocolLogical};
    DeviceIdentity identity{};
    // DeviceRuntime fills its registry-verified source scope. Empty is legal
    // for legacy transports without a verified physical key.
    std::string physical_id;
    std::string subdevice_id;
    std::uint64_t sequence{};
    std::uint64_t host_arrival_ns{};
    InputProvenance provenance{};
    std::vector<SensorSample> sensor_samples;
    std::vector<HidSensorSampleTime> sensor_sample_times;
    // Optional v1 diagnostic companions (raw bits, pre-projection values, SI)
    // remain available without mislabeling them as standard HID Input items.
    std::vector<HidReportFieldValue> field_facts;
};

// One stable logical declaration per session. For private protocols this
// synthesizes a standard descriptor from their existing logical HID fields;
// it never claims that the controller itself supplied those descriptor bytes.
// A legacy numbered-only producer gets a basic controls-only declaration.
class StandardHidOutput {
public:
    static std::unique_ptr<StandardHidOutput> create(
        const UnifiedPhysicalInputFrame& first, std::string* error = nullptr);
    bool encode(const UnifiedPhysicalInputFrame&, StandardHidInput&,
                std::string* error = nullptr) const;
    const std::shared_ptr<const std::vector<std::uint8_t>>& descriptor() const noexcept {
        return descriptor_;
    }
    bool accepts(const UnifiedPhysicalInputFrame&) const noexcept;

private:
    struct Slot {
        std::uint32_t field{};
        std::uint16_t ordinal{};
        std::uint32_t bit_offset{};
        std::uint8_t bits{};
    };
    struct Layout {
        std::uint8_t id{};
        std::uint32_t bits{};
        std::vector<Slot> slots;
    };
    bool prepare(const UnifiedPhysicalInputFrame&, std::string*);
    std::shared_ptr<const HidInputDescription> source_description_;
    std::shared_ptr<const HidInputDescription> effective_description_;
    std::shared_ptr<const std::vector<std::uint8_t>> descriptor_;
    std::vector<Layout> layouts_;
    DeviceCapabilities capabilities_{};
    bool legacy_{};
    bool numbered_{};
    std::optional<std::uint32_t> contact_count_field_;
};

using StandardHidSink = std::function<void(const StandardHidInput&)>;

} // namespace mapper::input
