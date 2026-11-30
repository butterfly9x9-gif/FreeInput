#pragma once
#include "input/protocol.h"
namespace mapper::input::protocols {
class Xbox360WirelessDriver final : public ProtocolDriver {
public:
    std::string_view id() const noexcept override {return "xbox360-wireless-receiver";}
    int priority() const noexcept override {return 100;}
    TransportCapabilities required_capabilities() const noexcept override {return 0;}
    bool permits_feedback_write(Bus, std::span<const std::uint8_t>) const noexcept override;
    bool matches(const ProtocolCandidate&) const noexcept override;
    std::string_view subdevice_id(const ProtocolCandidate&) const noexcept override;
    bool permits_input_lifecycle_write(std::span<const std::uint8_t>) const noexcept override;
    std::unique_ptr<ProtocolDevice> create(const ProtocolCandidate&) const override;
};
}
