#pragma once
#include "core/mapping/stick_processing.h"

namespace mapper::core::behavior {
struct Curve {
    std::vector<stick_processing::Point> knots;
    bool inverse{};
    bool bounded{};
    double apply(double t) const;
};
}
