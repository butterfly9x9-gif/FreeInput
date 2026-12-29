#pragma once
#include <cstdint>

namespace mapper::core::behavior {
using Time = std::uint64_t; // monotonic nanoseconds
using Slot = std::uint32_t; // compact indices local to one immutable plan
constexpr Time ms = 1'000'000;
}
