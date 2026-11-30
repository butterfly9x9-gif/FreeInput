#pragma once
#include "contracts/motion_result.h"
#include <algorithm>
namespace mapper::core::quaternion_motion {
class SphericalDirection {
public:
    void reset() noexcept {initialized_=false;horizontal_=vertical_=radius_=0;}
    RelativeDirection update(Quat q) {
        const auto d=rotate(q,{0,0,1});
        const auto radius=std::hypot(d.x,d.z);
        const auto h=radius<1e-12&&initialized_?horizontal_:std::atan2(d.x,d.z);
        const auto v=std::atan2(d.y,radius);
        if(!initialized_){initialized_=true;horizontal_=h;vertical_=v;radius_=radius;return {};}
        auto delta=std::remainder(h-horizontal_,2*std::numbers::pi);
        // Longitude is ill-conditioned at the pole. Scale its relative motion
        // by the available horizontal arc instead of magnifying tiny noise.
        delta*=std::min(1.0,std::min(radius,radius_)/1e-3);
        horizontal_=h; const auto dv=v-vertical_;vertical_=v;radius_=radius;
        return {delta,dv};
    }
private:bool initialized_{};double horizontal_{},vertical_{},radius_{};
};
}
