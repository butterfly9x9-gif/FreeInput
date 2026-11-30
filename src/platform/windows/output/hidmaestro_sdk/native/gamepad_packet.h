#pragma once
#include "persona_profile.h"
#include <array>
#include <cstddef>
#include <cstdint>

namespace mapper::platform::windows::output {
struct GamepadState;
namespace sdk {
struct EncodedGamepad {
    std::array<std::uint8_t,63> hid_data{};
    std::size_t hid_size{};
    std::array<std::uint8_t,14> gip_data{};
    bool has_gip{};
};
// Historical HMGamepadState button and hat order, with GamepadSession's
// six normalized axes. Returns false for a value the persona cannot encode.
bool encode_gamepad(Persona,const GamepadState&,EncodedGamepad&) noexcept;
}
}
