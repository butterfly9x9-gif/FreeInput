#pragma once
#include "input/protocol.h"
namespace mapper::input::protocols {
class GameSirDriver final:public ProtocolDriver {
public:
    std::string_view id() const noexcept override{return "gamesir-enhanced-hid";}
    int priority() const noexcept override{return 120;}
    bool matches(const ProtocolCandidate&) const noexcept override;
    bool permits_input_lifecycle_write(std::span<const std::uint8_t>) const noexcept override;
    std::unique_ptr<ProtocolDevice> create(const ProtocolCandidate&) const override;
};
}
