#pragma once
#include "input/protocol.h"
namespace mapper::input::protocols {
class Switch2UsbDriver final : public ProtocolDriver {
public:
    std::string_view id() const noexcept override {return "switch2-usb";}
    int priority() const noexcept override {return 110;}
    TransportCapabilities required_capabilities() const noexcept override {
        return capability(TransportCapability::HidIo)|capability(TransportCapability::UsbControlIo)|capability(TransportCapability::UsbBulkIo);
    }
    bool matches(const ProtocolCandidate&) const noexcept override;
    PairRole pair_role(const ProtocolCandidate&) const noexcept override;
    bool permits_input_usb_interface(std::uint8_t) const noexcept override;
    bool permits_input_usb_bulk(const UsbEndpointInfo&,std::span<const std::uint8_t>,std::uint32_t) const noexcept override;
    std::unique_ptr<ProtocolDevice> create(const ProtocolCandidate&) const override;
};
}
