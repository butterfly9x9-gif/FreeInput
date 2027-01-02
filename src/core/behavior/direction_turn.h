#pragma once
#include "core/behavior/turn_timing.h"
#include "core/behavior/follow_rotation.h"
#include "core/geometry/vector.h"
#include <optional>

namespace mapper::core::behavior {
// The upstream range owns entry and release. Inside that range only
// direction matters, so the same angular path is reversible at any radius.
class DirectionTurn {
    double units_per_degree_;
    FollowRotation rotation_;
    std::optional<double> previous_;
    Time start_{},duration_{};
    double target_{},sent_{};
public:
    explicit DirectionTurn(double units_per_degree):units_per_degree_(units_per_degree){}
    Time remaining(Time now)const{
        const auto elapsed=now-start_;
        const Time initial=elapsed<duration_?duration_-elapsed:0;
        return std::max(initial,rotation_.remaining(now));
    }
    double advance(Time now){
        double delta=rotation_.advance(now)*units_per_degree_;
        if(duration_){
            const double left=1-std::min(1.,double(now-start_)/duration_);
            const double position=target_*(1-left*left);
            delta+=position-sent_;
            sent_=position;
            if(!left)duration_=0;
        }
        return delta;
    }
    // Releasing stops tracking, but the initial turn still finishes.
    double release(Time now){
        const double delta=advance(now);
        if(previous_){
            previous_.reset();
            rotation_={};
        }
        return delta;
    }
    double sample(geometry::Vec v,Time now,const TurnTiming& timing,bool follow){
        if(!v.x&&!v.y)return release(now);
        const double bearing=v.bearing();
        if(!previous_){
            // A new flick replaces the unsent tail before this sample can
            // advance it. Previously emitted motion stays where it was.
            previous_=bearing;
            const double degrees=bearing>180?bearing-360:bearing;
            target_=degrees*units_per_degree_;
            start_=now;
            sent_=0;
            duration_=target_?timing.duration(degrees):0;
            return duration_?0:target_;
        }
        double delta=advance(now);
        if(follow){
            const double change=std::fmod(bearing-*previous_+540.,360.)-180.;
            delta+=rotation_.sample(now,change)*units_per_degree_;
        }
        previous_=bearing;
        return delta;
    }
};
}
