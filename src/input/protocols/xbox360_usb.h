#pragma once
#include "input/protocol.h"

namespace mapper::input::protocols {
class Xbox360UsbDriver final : public ProtocolDriver {
public:
    std::string_view id() const noexcept override { return "xbox360-wired-usb"; }
    int priority() const noexcept override { return 100; }
    // The sole transport source owns USB interrupt acquisition. This input
    // parser needs no HID commands, bulk transfer or control writes.
    TransportCapabilities required_capabilities() const noexcept override { return 0; }
    bool permits_feedback_write(Bus, std::span<const std::uint8_t>) const noexcept override;
    bool matches(const ProtocolCandidate&) const noexcept override;
    std::unique_ptr<ProtocolDevice> create(const ProtocolCandidate&) const override;
};
}
