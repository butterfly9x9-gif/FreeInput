#pragma once
#include "input/protocol.h"
namespace mapper::input::protocols {
// Shared DS4-family byte protocol; both USB and Bluetooth, no SDL runtime.
class Ps4Driver final:public ProtocolDriver {
public:
    std::string_view id() const noexcept override {return "ps4-hid";}
    int priority() const noexcept override {return 100;}
    bool permits_feedback_write(Bus, std::span<const std::uint8_t>) const noexcept override;
    bool matches(const ProtocolCandidate&) const noexcept override;
    bool permits_input_lifecycle_write(std::span<const std::uint8_t>) const noexcept override;
    bool probe(const ProtocolCandidate&,ProtocolIO&) const override;
    std::unique_ptr<ProtocolDevice> create(const ProtocolCandidate&) const override;
};
}
