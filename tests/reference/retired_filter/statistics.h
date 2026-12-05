#pragma once
#include <cmath>
#include <compare>
#include <numbers>
#include <stdexcept>
#include <algorithm>
#include <array>
#include <cstddef>

namespace mapper::test_reference::retired_filter {
// Aim-space angular velocity: x = horizontal, y = vertical, rad/s.
// No physical third axis or attitude state can enter this algorithm.
struct AimRate2D {
    double x{},y{};
    auto operator<=>(const AimRate2D&) const = default;
};
using Vec2 = AimRate2D;
inline Vec2 operator+(Vec2 a,Vec2 b){return {a.x+b.x,a.y+b.y};}
inline Vec2 operator-(Vec2 a,Vec2 b){return {a.x-b.x,a.y-b.y};}
inline Vec2 operator*(Vec2 a,double s){return {a.x*s,a.y*s};}
inline double dot(Vec2 a,Vec2 b){return a.x*b.x+a.y*b.y;}
inline double norm(Vec2 a){return std::hypot(a.x,a.y);}
inline bool finite(Vec2 a){return std::isfinite(a.x)&&std::isfinite(a.y);}
// Storage is bounded without manufacturing a sample cadence. Overflow invalidates
// the statistic so the caller can conservatively bypass instead of truncating time.
class Window {
    struct Interval { Vec2 rate; double begin{},end{}; };
    std::array<Interval,2048> values_{};
    std::size_t first_{},count_{};
public:
    struct Summary { double rms{},direction{1},duration{}; bool valid{}; double peak{}; };
    bool push(Vec2 rate,double begin,double end,double retain) {
        while(count_ && values_[first_].end<=end-retain) {
            first_=(first_+1)%values_.size();--count_;
        }
        if(count_==values_.size())return false;
        values_[(first_+count_)%values_.size()]={rate,begin,end};++count_;
        return true;
    }
    Summary summarize(double now,double width) const {
        Vec2 integral{};double energy=0,travel=0,duration=0,peak=0;
        for(std::size_t i=0;i<count_;++i) {
            const auto& v=values_[(first_+i)%values_.size()];
            const double dt=std::max(0.,std::min(now,v.end)-std::max(now-width,v.begin));
            if(dt>0)peak=std::max(peak,norm(v.rate));
            integral=integral+v.rate*dt;energy+=dot(v.rate,v.rate)*dt;
            travel+=norm(v.rate)*dt;duration+=dt;
        }
        if(!(duration>0))return {};
        return {std::sqrt(energy/duration),travel>0?std::clamp(norm(integral)/travel,0.,1.):1,
                duration,true,peak};
    }
};
inline double rise(double previous,double evidence,double dt,double tau) {
    return evidence<=previous?evidence:previous-std::expm1(-dt/tau)*(evidence-previous);
}
inline double smoothstep(double low,double high,double value) {
    const double u=std::clamp((value-low)/(high-low),0.,1.);
    return u*u*(3-2*u);
}
struct Constrained {Vec2 value;bool limited{},correction_limited{},amplification_limited{},zero_guard{};};
inline Constrained constrain(Vec2 input,Vec2 correction,double ratio) {
    const double speed=norm(input);
    if(speed==0)return {{},norm(correction)>0,false,false,true};
    bool limited=false,correction_limited=false,amplification_limited=false;
    const double size=norm(correction);
    if(size>ratio*speed){correction=correction*(ratio*speed/size);limited=true;correction_limited=true;}
    auto output=input+correction;
    const double magnitude=norm(output);
    if(magnitude>speed){output=output*(speed/magnitude);limited=true;amplification_limited=true;}
    return {output,limited,correction_limited,amplification_limited,false};
}
}
