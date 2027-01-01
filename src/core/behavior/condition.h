#pragma once
#include "core/behavior/clock.h"

namespace mapper::core::behavior {
// A level may be supplied by a key, a spatial predicate or a sensor gate.
// Recognizers know only the level and session clock. No wall time or report rate.
struct Condition {
    enum class Event { Hold, Toggle, Press, Release, Long, Double };
    Event event{Event::Hold};
    Time duration{};
    bool exit{};
};
}
