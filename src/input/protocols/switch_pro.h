#pragma once

#include "input/protocol.h"

namespace mapper::input::protocols {
enum class SwitchController {Pro,JoyConLeft,JoyConRight};

// Wired Nintendo Switch Pro profile. Protocol constants and calculations are
// port-adapted from pinned SDL 3.4.16 SDL_hidapi_switch.c; no SDL ABI is used.
class SwitchProDriver final : public ProtocolDriver {
public:
    std::string_view id() const noexcept override { return "switch-pro-usb"; }
    int priority() const noexcept override { return 100; }
    bool matches(const ProtocolCandidate&) const noexcept override;
    bool permits_feedback_write(Bus,std::span<const std::uint8_t>) const noexcept override;
    bool permits_input_lifecycle_write(std::span<const std::uint8_t>) const noexcept override;
    std::unique_ptr<ProtocolDevice> create(const ProtocolCandidate&) const override;
};

// Same protocol/device implementation; single physical controller only.
class SwitchBluetoothDriver final:public ProtocolDriver {
    SwitchController controller_;
public:
    explicit SwitchBluetoothDriver(SwitchController c):controller_(c){}
    std::string_view id() const noexcept override;
    int priority() const noexcept override {return 100;}
    bool matches(const ProtocolCandidate&) const noexcept override;
    PairRole pair_role(const ProtocolCandidate&) const noexcept override;
    bool permits_feedback_write(Bus,std::span<const std::uint8_t>) const noexcept override;
    bool permits_input_lifecycle_write(std::span<const std::uint8_t>) const noexcept override;
    std::unique_ptr<ProtocolDevice> create(const ProtocolCandidate&) const override;
};

// First-generation charging grip: each verified USB HID interface is one
// independently selected Joy-Con slot, not an implicitly joined controller.
class SwitchGripDriver final : public ProtocolDriver {
public:
    std::string_view id() const noexcept override {return "switch-joycon-grip-usb";}
    int priority() const noexcept override {return 100;}
    bool matches(const ProtocolCandidate&) const noexcept override;
    std::string_view subdevice_id(const ProtocolCandidate&) const noexcept override;
    bool permits_feedback_write(Bus,std::span<const std::uint8_t>) const noexcept override;
    bool permits_input_lifecycle_write(std::span<const std::uint8_t>) const noexcept override;
    std::unique_ptr<ProtocolDevice> create(const ProtocolCandidate&) const override;
};

} // namespace mapper::input::protocols
