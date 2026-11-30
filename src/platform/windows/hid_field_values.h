#pragma once

#include "input/protocol.h"

#include <memory>

namespace mapper::platform::windows {

// The preparsed-data handle is obtained without opening another input reader.
// Raw report delivery remains owned by WindowsHidTransport.
std::unique_ptr<mapper::input::HidFieldValueSource> make_hidp_field_values(
    const mapper::input::PlatformDeviceLocator& locator);

} // namespace mapper::platform::windows
