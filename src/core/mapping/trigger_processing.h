#pragma once
#include <algorithm>
#include <cmath>
#include <stdexcept>
namespace mapper::core::trigger_processing {
struct Config {
    double start{},full{1};
    void validate() const {
        if(!std::isfinite(start)||!std::isfinite(full)||start<0||full>1||start>=full)
            throw std::invalid_argument("trigger requires 0 <= start < full <= 1");
    }
};
inline double apply(const Config& c,double x) noexcept {
    return std::isfinite(x)?std::clamp((x-c.start)/(c.full-c.start),0.0,1.0):0;
}
class Digital {
public:
    bool update(double value,bool valid,double press,double release) noexcept {
        if(!valid||!std::isfinite(value)){held_=false;return false;}
        // A zero-width band preserves the old >= press / < release contract.
        if(!held_&&value>=press)held_=true;
        else if(held_&&value<release)held_=false;
        return held_;
    }
    void reset() noexcept {held_=false;}
private: bool held_{};
};
} // namespace mapper::core::trigger_processing
