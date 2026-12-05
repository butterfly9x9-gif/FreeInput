#pragma once

#include "input/protocol.h"

#include <memory>
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <hidsdi.h>
#include <hidpi.h>

namespace mapper::platform::windows {

// Explicit platform boundary also permits deterministic offline API fixtures.
struct HidPValueCalls {
    decltype(&HidP_GetData) data{&HidP_GetData};
    decltype(&HidP_GetUsageValueArray) array{&HidP_GetUsageValueArray};
};
bool extract_hidp_values(PHIDP_PREPARSED_DATA,const HIDP_CAPS&,
    std::span<const std::uint8_t>,const mapper::input::HidInputDescription&,
    std::vector<mapper::input::HidFieldValue>&,const HidPValueCalls& = {});

// The preparsed-data handle is obtained without opening another input reader.
// Raw report delivery remains owned by WindowsHidTransport.
std::unique_ptr<mapper::input::HidFieldValueSource> make_hidp_field_values(
    const mapper::input::PlatformDeviceLocator& locator);

} // namespace mapper::platform::windows
