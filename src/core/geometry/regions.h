#pragma once
#include "core/geometry/vector.h"
#include <algorithm>
#include <optional>
#include <stdexcept>
#include <vector>

namespace mapper::core::geometry {
// Radial limits are percentages. Angles use degrees. Direction indices
// 0..7 are clockwise, starting at north. A diagonal owns two adjacent bits.
struct Region {
    bool whole{},sector{};
    double lo{},hi{100},start{},width{360};
    int direction{-1};
};
inline constexpr unsigned direction_bits(int d) noexcept {
    if(d<0||d>7)return 0;
    return (1u<<(d/2))|(d%2?1u<<((d/2+1)%4):0);
}
inline unsigned nearest_direction(Vec v) noexcept {
    return v.length()>1e-8?direction_bits(int((v.bearing()+22.5)/45)%8):0;
}

struct Match {
    double gain{};
    unsigned directions{};
};

class Regions {
    std::vector<Region> regions_;
    bool directional_{};
public:
    bool empty()const noexcept {return regions_.empty();}
    void add(Region region){
        if(region.direction>7||region.direction< -1||(region.whole&&region.lo>=region.hi))
            throw std::invalid_argument("invalid region");
        regions_.push_back(region);
        directional_|=region.direction>=0;
    }
    // Lower angular edge inclusive, upper exclusive except for a domain's
    // terminal edge. All matching regions contribute, in any order.
    Match evaluate(Vec travel,std::optional<double> end_stop={})const noexcept {
        const double radius=travel.length()*100,a=travel.bearing();
        if(!std::isfinite(radius)||radius<1e-6)return {};
        const auto nearest=nearest_direction(travel);
        if(empty())return {1,nearest};
        Match match;
        for(const auto& region:regions_){
            if(radius+1e-8<region.lo||(!region.whole&&radius>region.hi+1e-8))continue;
            if(region.sector&&region.width<360){
                const auto offset=std::fmod(a-region.start+720.,360.);
                constexpr double eps=1e-7;
                const bool stop=end_stop&&std::abs(std::remainder(a-*end_stop,360.))<eps;
                if(offset>=region.width&&offset<360-eps&&(!stop||offset>region.width+eps))continue;
            }
            double scale=1;
            if(region.whole){
                if(radius<=region.lo)continue;
                scale=std::min(1.,(radius-region.lo)/(region.hi-region.lo))*100/radius;
            }
            match.gain=std::max(match.gain,scale);
            if(!directional_||region.direction>=0)
                match.directions|=region.direction<0?nearest:direction_bits(region.direction);
        }
        return match;
    }
};
}
