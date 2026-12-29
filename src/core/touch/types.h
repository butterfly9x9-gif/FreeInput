#pragma once
#include <cstdint>
#include <string>

namespace mapper::core::behavior {
struct TouchInput {
    enum class Action {Raw,Click,Contact,Position,Delta,Swipe,Stick} action{};
    enum class Outside {Stop,Clamp,Continue} outside{};
    enum class Origin {Any,Fixed,Circle,Ellipse} origin{};
    // Only centre-based sticks can restrict a landing. Rejected fingers must lift.
    enum class StartZone {Anywhere,Circle,Ellipse} start_zone{};
    double x{},y{},w{100},h{100},aspect{16./9},guard{},distance{15},zone{40},radius{32},dead{8};
    std::uint64_t swipe_limit_ns{}; // Zero allows a stroke of any duration.
    int rotations{},ways{8},direction{};
    unsigned active_directions{};
    std::string area;
    bool flipX{},flipY{},width{true},free{},continuous{},edge{};
};
}
