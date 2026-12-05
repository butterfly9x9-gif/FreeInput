#pragma once
#include <cstdint>
#include <memory>
#include <vector>

namespace freehid {
// The entire translation result. Source identity, host clocks, layout roles
// and consumer sample scheduling are deliberately not part of this value.
struct Report {
    std::shared_ptr<const std::vector<std::uint8_t>> descriptor;
    std::vector<std::uint8_t> bytes;
};
}
