#pragma once
#include <compare>
#include <cstdint>
#include <vector>

namespace mapper::core {
struct HidCollectionSelector {
    std::uint16_t usage_page{}, usage{}, instance{};
    auto operator<=>(const HidCollectionSelector&) const = default;
};
struct HidFieldSelector {
    std::uint16_t usage_page{}, usage{};
    std::uint8_t report_id{};
    std::uint16_t occurrence{};
    std::vector<HidCollectionSelector> collection_path;
    auto operator<=>(const HidFieldSelector&) const = default;
};
// A target identity is independent of any physical input's field identity.
// Slot selects a configured output instance; the Windows adapter checks
// whether its selected profile can actually submit this exact field.
struct HidOutputSelector {
    std::uint16_t slot{};
    HidFieldSelector field;
    auto operator<=>(const HidOutputSelector&) const = default;
};
enum class HidOutputKind : std::uint8_t { Button, Axis, Hat, RelativeAxis, Sensor };
struct HidOutputValue {
    HidOutputSelector target;
    HidOutputKind kind{};
    std::int32_t value{};
    auto operator<=>(const HidOutputValue&) const = default;
};
}
