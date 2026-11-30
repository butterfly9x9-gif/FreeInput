#pragma once

#include "input/protocol.h"

#include <optional>

namespace mapper::input {

// Explicit session pairing of two already-owned physical Joy-Con sources.
// Discovery/identity verification and transport stay with their DeviceRuntime
// instances. This class has no reader, clock, thread, or protocol commands.
// Its combined frame timestamp is a monotonic logical publication time when
// member Host observations arrive out of order. Current-member sensor sample
// metadata retains the actual physical report arrival; the combined timestamp
// must not be presented as that member's hardware measurement time.
struct PairMember {
    std::uint64_t instance{};
    DeviceIdentity identity{};
    std::string physical_id; // verified discovery identity, not VID/PID alone
};
enum class PairFeedStatus { Waiting, Published, InvalidSource, OutOfOrder };

// Only protocol-verified complementary roles may be paired. No VID/PID-only
// guess or App-side controller table is involved.
bool compatible_joycon_pair(ProtocolDriver::PairRole left,
                            ProtocolDriver::PairRole right) noexcept;

// Shared by input discovery and the live paired publisher.
std::shared_ptr<const HidInputDescription> joycon_pair_description(
    const HidInputDescription& left, const HidInputDescription& right);

class JoyConPair final {
public:
    JoyConPair(PairMember left, PairMember right, DeviceIdentity logical_identity);
    bool valid() const noexcept;
    PairFeedStatus feed(std::uint64_t instance, const UnifiedPhysicalInputFrame&, UnifiedPhysicalInputFrame& output);
    // Caller disconnects the logical Core source if this returns true.
    bool disconnect(std::uint64_t instance) noexcept;
    void reset() noexcept;
    DeviceIdentity logical_identity() const noexcept { return logical_identity_; }
    const UnifiedPhysicalInputFrame* member(std::uint64_t instance) const noexcept;
private:
    PairMember left_,right_;
    DeviceIdentity logical_identity_{};
    std::optional<UnifiedPhysicalInputFrame> left_state_,right_state_;
    std::shared_ptr<const HidInputDescription> hid_description_;
    std::uint64_t sequence_{},last_timestamp_{};
    bool published_{};
};

} // namespace mapper::input
