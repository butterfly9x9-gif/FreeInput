#pragma once
#include "input/input.h"
#include <string_view>
namespace mapper::platform::windows {
// Read-only devnode metadata. No HID open, installation or reader operation.
std::string hid_physical_instance_id(const mapper::input::PlatformDeviceLocator&);
// Match the software-device ancestry, not a persona VID/PID shared with real pads.
bool is_virtual_gamepad_devnode(std::wstring_view instance, std::wstring_view service) noexcept;
bool hid_has_virtual_gamepad_ancestor(const mapper::input::PlatformDeviceLocator&);
}
