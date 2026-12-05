#pragma once

#include <cstddef>
#include <cstdint>
#include <algorithm>
#include <array>
#include <cmath>
#include <optional>
#include <vector>

namespace mapper::input {

// Immutable per-session description of actual HID Input items or a private
// protocol's equivalent logical HID items. No platform handle or wire buffer.
enum class HidFieldKind : std::uint8_t { Button, Axis, Hat, Unsupported };
enum class HidFieldAddress : std::uint8_t { BitOffset, DataIndex, Logical };

struct HidCollectionNode {
    std::uint16_t usage_page{};
    std::uint16_t usage{};
    std::uint16_t parent{UINT16_MAX};
    std::uint16_t instance{}; // same Usage under the same parent, zero based
    std::uint8_t type{};       // HID Collection item type
};

struct HidInputField {
    HidFieldKind kind{HidFieldKind::Unsupported};
    std::uint16_t usage_page{};
    std::uint16_t usage{};
    std::uint16_t usage_min{};
    std::uint16_t usage_max{};
    std::uint8_t report_id{};
    std::uint8_t bit_size{};
    std::uint32_t bit_offset{}; // payload-relative when address is BitOffset
    std::int64_t logical_min{};
    std::int64_t logical_max{};
    std::optional<std::int64_t> physical_min;
    std::optional<std::int64_t> physical_max;
    std::optional<std::int8_t> unit_exponent;
    std::optional<std::uint32_t> unit;
    std::uint32_t control_index{}; // legacy numbered projection only
    bool variable{};
    bool relative{};
    HidFieldAddress address{HidFieldAddress::BitOffset};
    std::uint16_t data_index{}; // meaningful only for DataIndex addressing
    std::uint16_t link_collection{UINT16_MAX}; // index in collections when present
    std::uint16_t report_count{1};
    bool has_null{};
    // Explicit array selector usages, in logical-index order. Empty uses the
    // declared Usage Minimum/Maximum range. Values include the Usage Page.
    std::vector<std::uint32_t> array_usages;
    std::uint16_t array_slot{}; // ordinal within an Array Input or HidP value array
    bool value_array{}; // repeated Variable values extracted with HidP_GetUsageValueArray
};

inline std::optional<std::uint32_t> hid_array_usage(const HidInputField& field,std::int64_t logical) noexcept {
    if(field.variable||logical<field.logical_min||logical>field.logical_max)return {};
    const auto index=static_cast<std::uint64_t>(logical)-static_cast<std::uint64_t>(field.logical_min);
    if(!field.array_usages.empty())return index<field.array_usages.size()?std::optional(field.array_usages[index]):std::nullopt;
    if(field.usage_max<field.usage_min||index>std::uint64_t(field.usage_max-field.usage_min))return {};
    return (std::uint32_t(field.usage_page)<<16)|(field.usage_min+static_cast<std::uint32_t>(index));
}
inline bool hid_array_contains(const HidInputField& field,std::uint16_t page,std::uint16_t usage) noexcept {
    if(!field.array_usages.empty())return std::find(field.array_usages.begin(),field.array_usages.end(),(std::uint32_t(page)<<16)|usage)!=field.array_usages.end();
    return field.usage_page==page&&usage>=field.usage_min&&usage<=field.usage_max;
}

struct HidInputDescription {
    enum class Origin : std::uint8_t { DeviceDescriptor, PlatformDescriptor, ProtocolLogical };
    std::vector<HidInputField> fields;
    std::vector<std::uint32_t> report_bits; // payload bits, indexed by Report ID
    std::size_t buttons{}; // legacy projection capacities
    std::size_t axes{};
    std::size_t hats{};
    bool numbered_reports{};
    std::uint16_t input_report_bytes{};
    std::vector<HidCollectionNode> collections;
    Origin origin{Origin::DeviceDescriptor};
    // Version 1 permits the explicitly typed calibrated/normalized companion
    // values and pre-projection private-protocol value in each report item.
    // Zero denotes ordinary HID logical values only.
    std::uint16_t semantic_extension_version{};
    // Present when the platform exposes the actual Report Descriptor. HidP
    // may expose only preparsed metadata; an empty buffer never claims that
    // a synthetic descriptor was read from the device. Output/Feature items
    // remain in these original bytes, not misclassified as Input fields.
    std::vector<std::uint8_t> raw_report_descriptor;
};

inline std::int16_t normalize_hid_axis(std::int64_t value, std::int64_t min,
                                       std::int64_t max) noexcept {
    if (max <= min) return 0;
    const double clamped = std::clamp<double>(value, min, max);
    const double normalized = (clamped - min) * 65535.0 /
        (static_cast<double>(max) - min) - 32768.0;
    return static_cast<std::int16_t>(std::clamp(std::lround(normalized), -32768L, 32767L));
}

inline std::uint8_t decode_hid_hat(std::int64_t value, std::int64_t min,
                                   std::int64_t max) noexcept {
    if (value < min || value > max || max - min < 3) return 0;
    const int direction = static_cast<int>(std::lround((value - min) * 8.0 / (max - min + 1)));
    static constexpr std::array<std::uint8_t, 8> hats{1, 3, 2, 6, 4, 12, 8, 9};
    return hats[static_cast<std::size_t>(direction) % hats.size()];
}

} // namespace mapper::input
