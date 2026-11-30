#include "platform/windows/platform.h"

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

namespace mapper::platform::windows {

std::uint64_t WindowsClock::monotonic_time_ns() const
{
    LARGE_INTEGER counter{}, frequency{};
    QueryPerformanceCounter(&counter);
    QueryPerformanceFrequency(&frequency);
    return static_cast<std::uint64_t>(counter.QuadPart / frequency.QuadPart) * 1'000'000'000ULL +
        static_cast<std::uint64_t>(counter.QuadPart % frequency.QuadPart) * 1'000'000'000ULL /
            static_cast<std::uint64_t>(frequency.QuadPart);
}

} // namespace mapper::platform::windows
