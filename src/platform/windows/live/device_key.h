#pragma once
#include <string>
#include <string_view>

namespace mapper::platform::windows::live {
std::string device_key(std::string_view logical_id);
}
