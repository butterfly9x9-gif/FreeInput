#pragma once
#include <cstdint>
#include <span>
#include <vector>

namespace mapper::platform::windows::output::sdk {
enum class Persona { Xbox360, DualShock4 };
struct PersonaProfile {
    std::uint16_t vendor_id, product_id, input_report_bytes;
    const wchar_t* product;
    std::span<const std::uint8_t> descriptor;
};
PersonaProfile persona_profile(Persona);
std::vector<std::uint8_t> encode_runtime_profile(Persona);
}
