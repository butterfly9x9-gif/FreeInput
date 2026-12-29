#pragma once
#include <algorithm>
#include <cmath>
#include <limits>
namespace mapper::core {
inline double take_whole_counts(double& residual){
    const auto nearest=std::round(residual);
    const auto ulps=16*std::numeric_limits<double>::epsilon()*std::max(1.0,std::abs(residual));
    const auto whole=std::abs(residual-nearest)<=ulps?nearest:std::trunc(residual);
    residual-=whole;
    return whole;
}
}
