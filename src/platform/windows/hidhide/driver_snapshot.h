#pragma once
#include "platform/windows/hidhide/hidhide_host.h"
#include <span>

namespace windows_host::hidhide {
// One read-only handle covers both lists and both flags. No HidHide CLI
// text, device enumeration, or mutations are involved in a snapshot.
HidHideStatus read_driver_snapshot();
std::vector<std::wstring> decode_driver_list(std::span<const wchar_t> data);
std::wstring driver_image_name(const std::filesystem::path& executable);
}
