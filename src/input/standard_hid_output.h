#pragma once

#include "input/input.h"
#include "input/translated_report.h"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace mapper::input {

std::shared_ptr<HidInputDescription> numbered_controls_description(std::size_t buttons,std::size_t axes,std::size_t hats);

// One stable logical declaration per session. For private protocols this
// synthesizes a standard descriptor from their existing logical HID fields;
// it never claims that the controller itself supplied those descriptor bytes.
// A legacy numbered-only producer gets a basic controls-only declaration.
class StandardHidOutput {
public:
    static std::unique_ptr<StandardHidOutput> create(
        const UnifiedPhysicalInputFrame& first, std::string* error = nullptr);
    bool encode(const UnifiedPhysicalInputFrame&, freehid::Report&,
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
    std::vector<std::uint32_t> timestamp_fields_;
};

using StandardHidSink = std::function<void(const freehid::Report&)>;

} // namespace mapper::input
