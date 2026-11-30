#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <stdexcept>
#include <vector>

namespace mapper::core::gyro_motion {
// Portable, versioned result of an OFFLINE game measurement. No capture/PC APIs.
struct ResponseKnot { double output{}, radians_per_second{}; bool operator==(const ResponseKnot&) const = default; };
struct GameResponse {
    unsigned version{1};
    // Positive X, negative X, positive Y, negative Y camera motion.
    std::array<std::vector<ResponseKnot>,4> curves;
    int horizontal_sign{1}, vertical_sign{1};
    bool operator==(const GameResponse&) const = default;
};
inline void validate(const GameResponse& r) {
    if(r.version!=1 || std::abs(r.horizontal_sign)!=1 || std::abs(r.vertical_sign)!=1)
        throw std::invalid_argument("invalid game response version/direction");
    for(const auto& curve:r.curves) {
        if(curve.size()<3 || curve.size()>128 || curve.front().radians_per_second!=0 || curve.back().output!=1)
            throw std::invalid_argument("game response needs zero, measured interior and full output");
        double last_output=-1,last_rate=-1;
        for(auto p:curve) {
            if(!std::isfinite(p.output)||!std::isfinite(p.radians_per_second)||p.output<0||p.output>1||
               p.radians_per_second<0||p.radians_per_second>100 || p.output<=last_output || p.radians_per_second<=last_rate)
                throw std::invalid_argument("game response must be finite and strictly monotone");
            last_output=p.output;last_rate=p.radians_per_second;
        }
    }
}
inline double inverse_response(double speed,const std::vector<ResponseKnot>& curve) noexcept {
    if(speed<=0)return 0; // Deadzone must never create motion at rest.
    if(speed>=curve.back().radians_per_second)return 1;
    const auto b=std::lower_bound(curve.begin(),curve.end(),speed,[](auto p,double s){return p.radians_per_second<s;});
    if(b==curve.begin())return b->output;
    const auto a=*(b-1);
    return a.output+(b->output-a.output)*(speed-a.radians_per_second)/(b->radians_per_second-a.radians_per_second);
}
inline std::array<double,2> calibrated_stick(std::array<double,2> rate,const GameResponse& model) noexcept {
    if(!std::isfinite(rate[0])||!std::isfinite(rate[1]))return {};
    const auto& x=model.curves[rate[0]<0?1:0];const auto& y=model.curves[rate[1]<0?3:2];
    // Scale the desired CAMERA velocity as a vector when saturating; independently
    // clipping stick components would change camera direction for unequal X/Y curves.
    double scale=1;
    if(std::abs(rate[0])>x.back().radians_per_second)scale=std::min(scale,x.back().radians_per_second/std::abs(rate[0]));
    if(std::abs(rate[1])>y.back().radians_per_second)scale=std::min(scale,y.back().radians_per_second/std::abs(rate[1]));
    const auto eval=[&](double s){return std::array<double,2>{inverse_response(std::abs(rate[0])*s,x),inverse_response(std::abs(rate[1])*s,y)};};
    auto result=eval(scale);
    if(std::hypot(result[0],result[1])>1){
        double lo=0,hi=scale;
        for(int i=0;i<24;++i){double mid=(lo+hi)*.5;auto v=eval(mid);if(std::hypot(v[0],v[1])>1)hi=mid;else lo=mid;}
        result=eval(lo);
    }
    result[0]*=(rate[0]<0?-1:1)*model.horizontal_sign;
    result[1]*=(rate[1]<0?-1:1)*model.vertical_sign;
    return result;
}
}
