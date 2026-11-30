#pragma once
#include <algorithm>
#include <cmath>

namespace mapper::core::response_segment {
// Rational interpolation: exact endpoints, monotonic, no overshoot. Bend is
// authored in [-100,100]; zero preserves the legacy straight segment exactly.
inline double evaluate(double t, double bend) noexcept {
    t=std::clamp(t,0.0,1.0);
    const double k=std::exp2(bend/25.0);
    return t/(k+(1-k)*t);
}
inline bool valid(double bend) noexcept {
    return std::isfinite(bend)&&bend>=-100&&bend<=100;
}
}

namespace mapper::core::response_segment {
// Harmonic shared tangent: zero beside a plateau, bounded by twice either
// secant. Hermite intervals remain monotone and pass through every knot.
template<class Points> inline double tangent(const Points& p,std::size_t i){
    const auto secant=[&](std::size_t a){return (p[a+1].y-p[a].y)/(p[a+1].x-p[a].x);};
    if(i==0)return secant(0);
    if(i+1==p.size())return secant(i-1);
    const double l=secant(i-1),r=secant(i);
    return l>0&&r>0?2*l*r/(l+r):0;
}
template<class Points> inline double between(const Points& p,std::size_t i,double t,bool flat_start=false,bool flat_end=false){
    const auto& a=p[i];const auto& b=p[i+1];t=std::clamp(t,0.,1.);
    if(!a.smooth&&!b.smooth&&!flat_start&&!flat_end)return a.y+(b.y-a.y)*evaluate(t,a.bend);
    const double dx=b.x-a.x,dy=b.y-a.y;
    const double m0=flat_start?0:a.smooth?tangent(p,i)*dx:dy,m1=flat_end?0:b.smooth?tangent(p,i+1)*dx:dy;
    const double t2=t*t,t3=t2*t;
    return (2*t3-3*t2+1)*a.y+(t3-2*t2+t)*m0+(-2*t3+3*t2)*b.y+(t3-t2)*m1;
}
}
