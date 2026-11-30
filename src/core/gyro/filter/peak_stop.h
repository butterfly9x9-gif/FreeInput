#pragma once
#include "core/gyro/filter/reversals.h"

namespace mapper::core::gyro_filter {
// Independent raw-speed history and stop confirmation. The engine combines its
// contribution with WDP and applies the shared output constraints exactly once.
class PeakStop {
    double confirmation_{},experimental_peak_{};
    struct Speed {double time{},speed{};};
    std::array<Speed,2048> speeds_{};std::size_t first_{},count_{};
public:
    bool advance(Vec2 x,Vec2 previous,double speed,double dt,double now,
                 double legacy_peak,const Config& config,double& stop) {
        if(config.parameter_version>=3)experimental_peak_=std::max(speed,experimental_peak_*std::exp(-dt/config.peak_tau));
        const double stop_peak=config.parameter_version>=3?experimental_peak_:legacy_peak;
        while(count_>1 && speeds_[(first_+1)%speeds_.size()].time<=now-config.brake_history){first_=(first_+1)%speeds_.size();--count_;}
        double past=0;
        bool history=count_ && speeds_[first_].time<=now-config.brake_history;
        if(history)past=speeds_[first_].speed;
        if(count_==speeds_.size())return false;
        speeds_[(first_+count_)%speeds_.size()]={now,speed};++count_;
        double request=0;
        if(history && stop_peak>0 && speed<=norm(previous) && Reversals::cosine(x,previous)>=config.stop_direction_cos) {
            request=config.peak_limit*smoothstep(config.peak_min,config.stop_peak_multiplier*config.peak_min,stop_peak)*
                (1-smoothstep(config.stop_tail_low,config.stop_tail_high,speed/stop_peak))*smoothstep(config.stop_brake_low,config.stop_brake_high,std::clamp((past-speed)/stop_peak,0.,1.));
        }
        confirmation_=request>0?confirmation_+dt:0;
        stop=config.peak_stop && confirmation_>=config.confirm?request:0;
        return true;
    }
};
}
