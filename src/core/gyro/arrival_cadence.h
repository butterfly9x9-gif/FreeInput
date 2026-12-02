#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace mapper::core {
// Mapper consumer policy for reports without a trustworthy sensor clock.
// One observation is one Host report arrival, not a physical sample time.
struct ArrivalCadence {
    // Startup reference only; replaced as soon as Host cadence is observed.
    std::uint64_t last_arrival{}, timeline{}, interval{5'000'000}, remainder{},gap_sum{}, arrival_sum{}, long_sum{};
    std::array<std::uint64_t,4> gaps{};
    std::array<std::uint64_t,32> arrivals{};
    std::size_t gap_count{},gap_next{},arrival_count{},arrival_next{};
    unsigned long_count{};
    unsigned fast_count{};
    std::uint64_t fast_sum{};
    bool fast_confirmed{};
    bool slow_confirmed{},started{};
    std::uint64_t observe(std::uint64_t arrival,std::size_t samples);
};
} // namespace mapper::core
