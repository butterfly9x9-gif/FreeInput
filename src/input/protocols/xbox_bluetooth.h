#pragma once
#include "input/protocol.h"

namespace mapper::input::protocols {
class XboxBluetoothDriver final : public ProtocolDriver {
public:
    std::string_view id() const noexcept override { return "xbox-bluetooth-hid"; }
    int priority() const noexcept override { return 100; }
    bool permits_feedback_write(Bus, std::span<const std::uint8_t>) const noexcept override;
    bool matches(const ProtocolCandidate&) const noexcept override;
    std::unique_ptr<ProtocolDevice> create(const ProtocolCandidate&) const override;
};
}
