#pragma once

#include "input/input.h"

namespace mapper::platform::windows {

// Windows-only service implementation. Discovery, HID transport and PC output
// are migration work, not silently substituted with placeholders here.
class WindowsClock final : public input::PlatformServices {
public:
    std::uint64_t monotonic_time_ns() const override;
};

} // namespace mapper::platform::windows
