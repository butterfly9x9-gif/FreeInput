#pragma once
#include "input/protocol.h"

namespace mapper::input {
// FreeInput-owned, parsed standard HID snapshot for discovery/preflight. An
// absent description is deferred; the first live descriptor is authoritative.
struct InputDescription {
    std::shared_ptr<const HidInputDescription> hid;
    DeviceCapabilities capabilities{};
};
InputDescription inspect_input(const ProtocolRegistry&,const ProtocolCandidate&);
bool input_supports_feedback(const ProtocolRegistry&,const ProtocolCandidate&);
}
