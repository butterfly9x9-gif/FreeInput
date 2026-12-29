#pragma once
#include "response_segment.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <vector>

namespace mapper::core::stick_processing {
struct Point {double x{},y{},bend{};bool smooth{};}; // bend belongs to the outgoing segment
enum class Deadzone { Radial, Axial };
struct Config {
    Deadzone mode{Deadzone::Radial};
    double inner{},outer{}; // fractions removed from the centre and rim
    std::vector<Point> curve{{0,0},{1,1}};
    void validate() const {
        if((mode!=Deadzone::Radial&&mode!=Deadzone::Axial) ||
           !std::isfinite(inner)||!std::isfinite(outer)||inner<0||outer<0||inner+outer>=1)
            throw std::invalid_argument("stick deadzones require inner>=0, outer>=0, inner+outer<1");
        if(curve.size()<2||curve.size()>64||curve.front().x!=0||curve.back().x!=1)
            throw std::invalid_argument("stick curve requires 2..64 points with endpoints (0,0),(1,1)");
        for(std::size_t i=0;i<curve.size();++i) {
            const auto p=curve[i];
            if(!response_segment::valid(p.bend)||!std::isfinite(p.x)||!std::isfinite(p.y)||p.x<0||p.x>1||p.y<0||p.y>1 ||
                (i&&(p.x<=curve[i-1].x||p.y<curve[i-1].y)))
                throw std::invalid_argument("stick curve needs strictly increasing X and nondecreasing Y in [0,1]");
        }
    }
};
inline double interpolate(const Config& c,double x) {
    x=std::clamp(x,0.0,1.0);
    for(std::size_t i=1;i<c.curve.size();++i)if(x<=c.curve[i].x) {
        const auto a=c.curve[i-1],b=c.curve[i];
        return response_segment::between(c.curve,i-1,(x-a.x)/(b.x-a.x));
    }
    return c.curve.back().y;
}
inline double magnitude(const Config& c,double r) {
    if(r<=c.inner)return 0;
    return interpolate(c,std::clamp((r-c.inner)/(1-c.outer-c.inner),0.0,1.0));
}
// Range gates use travel after deadzones, before output response curves.
inline std::array<double,2> deadzoned(const Config& c,std::array<double,2> v) {
    if(!std::isfinite(v[0])||!std::isfinite(v[1]))return {};
    for(auto& axis:v)axis=std::clamp(axis,-1.,1.);
    const auto travel=[&](double r){return std::clamp((r-c.inner)/(1-c.inner-c.outer),0.,1.);};
    if(c.mode==Deadzone::Axial){for(auto& axis:v)axis=std::copysign(travel(std::abs(axis)),axis);return v;}
    const auto r=std::hypot(v[0],v[1]);if(r==0)return {};
    const auto gain=travel(r)/r;return {v[0]*gain,v[1]*gain};
}
inline std::array<double,2> apply(const Config& c,std::array<double,2> v) {
    if(!std::isfinite(v[0])||!std::isfinite(v[1]))return {};
    v[0]=std::clamp(v[0],-1.0,1.0);v[1]=std::clamp(v[1],-1.0,1.0);
    if(c.mode==Deadzone::Axial) {
        for(auto& axis:v)axis=std::copysign(magnitude(c,std::abs(axis)),axis);
        return v;
    }
    const auto r=std::hypot(v[0],v[1]);if(r==0)return {};
    const auto gain=magnitude(c,r)/r;return {v[0]*gain,v[1]*gain};
}
} // namespace mapper::core::stick_processing
