#pragma once
#include "core/geometry/contact.h"
#include <array>
#include <span>
#include <string>

namespace mapper::core::filters {
// Borrowed only during process(). Language adapters must snapshot retained values.
struct Controls {
    std::array<double,4> sticks{};
    std::array<double,2> triggers{};
    std::span<const std::string> names;
    std::span<const int> buttons,hats;
    std::span<const geometry::Contact> contacts;
    bool pressed{};
};
enum class Target { Gyro, Stick };
}
