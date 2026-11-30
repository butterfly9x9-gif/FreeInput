#pragma once
#include "input/protocol.h"

namespace mapper::input::protocols {
class Ps5DseDriver final : public ProtocolDriver {
public:
    std::string_view id() const noexcept override { return "ps5-wired-dualsense-edge"; }
    int priority() const noexcept override { return 100; }
    bool permits_feedback_write(Bus, std::span<const std::uint8_t>) const noexcept override;
    bool matches(const ProtocolCandidate&) const noexcept override;
    std::unique_ptr<ProtocolDevice> create(const ProtocolCandidate&) const override;
};
// Standard Sony USB layout shares parsing/calibration with Edge; not a second runtime.
class Ps5WiredDriver final : public ProtocolDriver {
public:
    std::string_view id() const noexcept override { return "ps5-wired-dualsense"; }
    int priority() const noexcept override { return 100; }
    bool permits_feedback_write(Bus, std::span<const std::uint8_t>) const noexcept override;
    bool matches(const ProtocolCandidate&) const noexcept override;
    std::unique_ptr<ProtocolDevice> create(const ProtocolCandidate&) const override;
};
// Sony Bluetooth uses the same full-state decoder/calibration, not another Runtime.
class Ps5BluetoothDriver final : public ProtocolDriver {
public:
    explicit Ps5BluetoothDriver(bool edge=false):edge_(edge) {}
    std::string_view id() const noexcept override {return edge_ ? "ps5-bluetooth-dualsense-edge":"ps5-bluetooth-dualsense";}
    int priority() const noexcept override {return 100;}
    bool permits_feedback_write(Bus, std::span<const std::uint8_t>) const noexcept override;
    bool matches(const ProtocolCandidate&) const noexcept override;
    bool permits_input_lifecycle_write(std::span<const std::uint8_t>) const noexcept override;
    std::unique_ptr<ProtocolDevice> create(const ProtocolCandidate&) const override;
private:
    bool edge_;
};
}
