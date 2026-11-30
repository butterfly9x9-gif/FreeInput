#pragma once
#include <array>
#include <algorithm>
#include <cmath>
#include <stdexcept>
namespace mapper::core::stick_region {
// Source-space annular sector: radius [inner, outer), clockwise bearing from up.
// Full travel includes radius 1 (square-stick diagonals are clamped to 1).
using Region=std::array<double,4>;
inline void validate(const Region& r) {
    for(double v:r)if(!std::isfinite(v))throw std::invalid_argument("non-finite stick region");
    if(r[0]<0||r[0]>=r[1]||r[1]>1||r[3]<=0||r[3]>180)
        throw std::invalid_argument("invalid stick region bounds");
}
inline bool contains(const Region& r,const std::array<double,2>& v) {
    const double radius=std::min(1.,std::hypot(v[0],v[1]));
    if(radius<r[0]||(r[1]<1&&radius>=r[1]))return false;
    if(r[3]>=180)return true;
    const double delta=std::remainder(std::atan2(v[0],-v[1])*180/3.14159265358979323846-r[2],360.);
    return delta>=-r[3]&&delta<r[3];
}
}
