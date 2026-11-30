#pragma once
#include "input/input.h"
namespace mapper::input::protocols {
// OUR numbered Xbox basic facts, not an XINPUT_STATE/Core public contract.
// Native stick Y is positive up; the portable Xbox convention is negative up.
struct XboxNativeBasic {
    std::array<bool,10> buttons{};
    std::array<double,4> sticks{}; // LX, LY, RX, RY in [-1,1]
    std::array<double,2> triggers{}; // independent LT/RT [0,1]
    std::uint8_t hat{};
    bool guide_supported{},guide_pressed{},battery_supported{};
    bool feedback_supported{};
    BatteryState battery{};
};
DeviceCapabilities xbox_native_basic_capabilities(bool guide=false,bool battery=false,bool feedback=false) noexcept;
bool normalize_xbox_native_basic(const XboxNativeBasic&,UnifiedPhysicalInputFrame&);
}
