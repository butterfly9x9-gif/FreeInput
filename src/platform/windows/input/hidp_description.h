#pragma once

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <hidsdi.h>
#include <hidpi.h>

#include "input/protocol.h"

#include <span>

namespace mapper::platform::windows::input {

// Windows-only metadata conversion. HidP does not reveal raw bit offsets, so
// fields are located by DataIndex + ReportID, never by a fabricated offset.
bool convert_hidp_input_description(
    const HIDP_CAPS& caps,
    std::span<const HIDP_BUTTON_CAPS> buttons,
    std::span<const HIDP_VALUE_CAPS> values,
    mapper::input::HidInputDescription& result,
    const char** error = nullptr,
    std::span<const HIDP_LINK_COLLECTION_NODE> collections = {});

} // namespace mapper::platform::windows::input
