#pragma once
#include "core/behavior/plan.h"

namespace mapper::core::behavior {
inline double range_level(const Input& rule,double x){
    const double lo=std::max(0,x<0?-rule.upper:rule.lower);
    const double hi=x<0?-rule.lower:rule.upper;
    return std::copysign(std::clamp((std::abs(x)*10000-lo)/std::max(1.,hi-lo),0.,1.),x);
}
inline Signal button_level(int direction){
    constexpr Vec d[]{{0,-1},{1,0},{0,1},{-1,0}};
    return direction>=0&&direction<4?Signal{d[direction],1u<<direction}:Signal{{1,0}};
}
}
