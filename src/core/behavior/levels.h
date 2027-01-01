#pragma once
#include "core/behavior/plan.h"

namespace mapper::core::behavior {
inline double range_level(const Input& rule,double x){
    // Use one span throughout an activation, including the return travel.
    const auto band=rule.hold.value_or(geometry::Band<int>{rule.lower,rule.upper});
    const double lo=std::max(0,x<0?-band.hi:band.lo);
    const double hi=x<0?-band.lo:band.hi;
    return std::copysign(std::clamp((std::abs(x)*10000-lo)/std::max(1.,hi-lo),0.,1.),x);
}
inline Signal button_level(int direction){
    constexpr Vec d[]{{0,-1},{1,0},{0,1},{-1,0}};
    return direction>=0&&direction<4?Signal{d[direction],1u<<direction}:Signal{{1,0}};
}
}
