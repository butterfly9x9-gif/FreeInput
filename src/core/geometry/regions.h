#pragma once
#include "core/geometry/vector.h"
#include "core/geometry/band.h"
#include <algorithm>
#include <optional>
#include <stdexcept>
#include <vector>

namespace mapper::core::geometry {
// Radial limits are percentages. Angles use degrees. Direction indices
// 0..7 are clockwise, starting at north. A diagonal owns two adjacent bits.
struct Region {
    bool sector{};
    double lo{},hi{100},start{},width{360};
    int direction{-1};
    std::optional<Band<double>> hold{};
    bool whole()const noexcept {return !sector&&lo==0&&hi==100;}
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
    bool directional_{},dynamic_{};
    bool accepts(const Region& region,double radius,double a,std::optional<double> end_stop,bool active)const noexcept{
        const auto band=Band<double>{region.lo,region.hi}.limits(region.hold,active);
        if(radius+1e-8<band.lo||radius>band.hi+1e-8)return false;
        if(!region.sector||region.width>=360)return true;
        const auto offset=std::fmod(a-region.start+720.,360.);
        constexpr double eps=1e-7;
        const bool stop=end_stop&&std::abs(std::remainder(a-*end_stop,360.))<eps;
        return offset<region.width-eps||offset>=360-eps||(stop&&offset<=region.width+eps);
    }
public:
    struct State {
        std::vector<unsigned char> active;
        void reset(){std::fill(active.begin(),active.end(),0);}
    };
    State make_state()const{return {std::vector<unsigned char>(dynamic_?regions_.size():0)};}
    bool empty()const noexcept {return regions_.empty();}
    void add(Region region){
        if(region.direction>7||region.direction< -1||!(0<=region.lo&&region.lo<region.hi&&region.hi<=100))
            throw std::invalid_argument("invalid region");
        if(region.hold&&!region.hold->covers({region.lo,region.hi},0,100))
            throw std::invalid_argument("invalid region hold band");
        dynamic_|=region.hold.has_value();
        regions_.push_back(region);
        directional_|=region.direction>=0;
    }
    // Lower angular edge inclusive, upper exclusive except for a domain's
    // terminal edge. All matching regions contribute, in any order.
    Match evaluate(Vec travel,std::optional<double> end_stop={},State* state=nullptr)const noexcept {
        const double radius=travel.length()*100,a=travel.bearing();
        if(!std::isfinite(radius)||radius<1e-6){if(state)state->reset();return {};}
        const auto nearest=nearest_direction(travel);
        if(empty())return {1,nearest};
        Match match;
        for(size_t i=0;i<regions_.size();++i){
            const auto& region=regions_[i];
            auto previous=state&&i<state->active.size()?&state->active[i]:nullptr;
            const bool hit=accepts(region,radius,a,end_stop,previous&&*previous);
            if(previous)*previous=hit;
            if(!hit)continue;
            // Ranges select an already shaped vector, without rescaling it.
            match.gain=1;
            if(!directional_||region.direction>=0)
                match.directions|=region.direction<0?nearest:direction_bits(region.direction);
        }
        return match;
    }
};
}
