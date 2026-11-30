#pragma once
#include "input/protocol.h"

namespace mapper::input {
enum class NativeAxisDomain { Signed, Unipolar };
// Numeric frontend helper only; no deadzone, direction preference or Mapping.
// Signed [-1,1] -> int16 endpoints, Unipolar [0,1] -> full carrier range.
bool normalize_native_axis(double, NativeAxisDomain, std::int16_t&) noexcept;

// Explicit physical or session-logical native sources, never inferred by PID.
class NativeStateDriver final : public ProtocolDriver {
public:
    std::string_view id() const noexcept override {return "native-state";}
    int priority() const noexcept override {return 0;}
    TransportCapabilities required_capabilities() const noexcept override {return capability(TransportCapability::NativeState);}
    std::string_view subdevice_id(const ProtocolCandidate& c) const noexcept override {return c.native_child_id;}
    bool matches(const ProtocolCandidate&) const noexcept override;
    std::unique_ptr<ProtocolDevice> create(const ProtocolCandidate&) const override;
};
}
