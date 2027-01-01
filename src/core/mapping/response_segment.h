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
// Normalized controls (e.g. physical travel) end at the last knot, with no
// upper plateau. Fit the local quadratic; clip slopes to prevent overshoot.
template<class Points> inline double bounded_tangent(const Points& p,std::size_t i){
    const auto slope=[&](std::size_t j){return (p[j+1].y-p[j].y)/(p[j+1].x-p[j].x);};
    if(p.size()==2)return slope(0);
    const auto j=i==0?0:std::min(i-1,p.size()-3);
    const double l=slope(j),r=slope(j+1);
    const double f=(p[i].x*2-p[j].x-p[j+1].x)/(p[j+2].x-p[j].x);
    const double m=l+(r-l)*f;
    const double a=i==0?l:i+1==p.size()?r:std::abs(l)<std::abs(r)?l:r;
    if((i>0&&i+1<p.size()&&l*r<=0)||a*m<=0)return 0;
    return std::copysign(std::min(std::abs(m),2*std::abs(a)),a);
}
template<class Points> inline double between(const Points& p,std::size_t i,double t,bool flat_start=false,bool flat_end=false,bool bounded=false){
    const auto& a=p[i];const auto& b=p[i+1];t=std::clamp(t,0.,1.);
    if(!a.smooth&&!b.smooth&&!flat_start&&!flat_end)return a.y+(b.y-a.y)*evaluate(t,a.bend);
    const double dx=b.x-a.x,dy=b.y-a.y;
    const auto slope=[&](std::size_t k){return bounded?bounded_tangent(p,k):tangent(p,k);};
    const double m0=flat_start?0:a.smooth?slope(i)*dx:dy,m1=flat_end?0:b.smooth?slope(i+1)*dx:dy;
    const double t2=t*t,t3=t2*t;
    return (2*t3-3*t2+1)*a.y+(t3-2*t2+t)*m0+(-2*t3+3*t2)*b.y+(t3-t2)*m1;
}
}
