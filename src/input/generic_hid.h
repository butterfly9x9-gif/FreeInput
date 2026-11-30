#pragma once

#include "input/protocol.h"

namespace mapper::input {

// PORT_ADAPT of the old project's portable HID 1.11 descriptor/bit parser.
// No Windows HidP or SDL object is part of this contract.
class GenericHidLayout {
public:
    static bool parse(std::span<const std::uint8_t> descriptor,
                      GenericHidLayout& result, const char** error = nullptr);
    static bool from_description(const HidInputDescription&, GenericHidLayout& result);
    bool decode(std::span<const std::uint8_t> report, UnifiedPhysicalInputFrame& output,
                std::uint64_t timestamp_ns, std::uint64_t sequence) const;
    HidInputDescription description() const;
    std::uint32_t report_bits(std::uint8_t report_id) const noexcept;
private:
    std::vector<HidInputField> fields_;
    std::vector<std::uint16_t> sample_ordinals_;
    std::size_t button_capacity_{};
    std::size_t axis_capacity_{};
    std::size_t hat_capacity_{};
    std::uint8_t max_report_id_{};
    std::vector<std::uint32_t> report_bits_;
    std::vector<HidCollectionNode> collections_;
    std::vector<std::uint8_t> raw_report_descriptor_;
};

class GenericHidDriver final : public ProtocolDriver {
public:
    std::string_view id() const noexcept override { return "generic-hid"; }
    int priority() const noexcept override { return -1000; }
    bool matches(const ProtocolCandidate&) const noexcept override;
    std::unique_ptr<ProtocolDevice> create(const ProtocolCandidate&) const override;
};

} // namespace mapper::input
