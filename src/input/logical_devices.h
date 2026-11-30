#pragma once
#include "input/protocol.h"
#include <optional>
#include <string>

namespace mapper::input {
// Physical grouping metadata when available; explicit SessionLogical sources
// may instead use a session ownership key. Never infer physical identity by VID/PID.
// The locator is kept only in the candidate at the platform edge.
struct IdentifiedInterface {
    ProtocolCandidate candidate;
    std::string physical_id;
};
struct LogicalDevice {
    std::string id;
    DeviceIdentity identity;
    std::string driver_id;
    std::vector<std::size_t> interfaces;
    std::optional<std::size_t> primary;
    std::string rejection;
    std::string physical_id; // unchanged attachment identity, never a synthetic child serial
    std::string subdevice_id; // protocol-declared slot, empty for legacy devices
};
std::vector<LogicalDevice> logical_devices(
    const std::vector<IdentifiedInterface>&, const ProtocolRegistry&);
// Empty selector means automatic ONLY when exactly one supported logical
// device exists. Explicit IDs must match exactly; never fall back to first.
std::size_t select_logical_device(const std::vector<LogicalDevice>&,
                                  const std::optional<std::string>& id = {});
}
