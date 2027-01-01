#pragma once
#include "core/behavior/turn_timing.h"
#include "core/geometry/vector.h"
#include <array>
#include <optional>

namespace mapper::core::behavior {
// Entry and release belong to the upstream range. The initial turn uses
// only the bearing. Radius is evidence of inward travel during follow.
class DirectionTurn {
    double units_per_degree_;
    static constexpr Time window=64;
    // A box filter in elapsed milliseconds: repeated controls in a batch
    // of IMU samples and extra timer wakes must not shorten its window.
    struct Rotation {
        std::array<double,window> bins{};
        Time tick{},until{};
        double sum{};
        double advance(Time now){
            double degrees=0;
            while(tick<until&&tick<now/ms){
                degrees+=sum/window;
                auto& old=bins[++tick%window];
                sum-=old;
                old=0;
            }
            if(tick==until)sum=0;
            return degrees;
        }
        double add(Time now,double delta){
            // JSM's automatic blend uses radians per direction sample.
            const double direct=std::clamp((std::abs(delta)*geometry::rad-.02)/.02,0.,1.);
            const double slow=delta*(1-direct);
            if(slow){
                tick=now/ms;
                until=tick+window;
                bins[tick%window]+=slow;
                sum+=slow;
            }
            return delta*direct;
        }
    } rotation_;
    struct Direction {
        double bearing,radius;

        double sweep_from(const Direction& previous,double seconds)const{
            const double delta=std::fmod(bearing-previous.bearing+540.,360.)-180.;
            const double inward=previous.radius-radius;
            if(!delta||inward<=0||seconds<=0)return delta;

            // Compare radial travel with arc length: even a large chord
            // between two points on the same circle is a deliberate sweep.
            const double arc=std::abs(delta)*geometry::rad*(radius+previous.radius)*.5;
            if(arc>=inward)return delta;
            // Fade in from 4 to 8 normalized radii/s. Preserve sweeps from
            // 45 degrees off inward, tapering the last quarter to avoid a step.
            constexpr double onset=4.,full=8.,taper=.25;
            const double speed=inward/seconds;
            const double amount=std::clamp((speed-onset)/(full-onset),0.,1.);
            const double alignment=std::min(1.,(inward-arc)/(taper*inward));
            return delta*(1-amount*alignment);
        }
    };
    std::optional<Direction> previous_;
    Time start_{},duration_{};
    double target_{},sent_{};
public:
    explicit DirectionTurn(double units_per_degree):units_per_degree_(units_per_degree){}
    Time remaining(Time now)const{
        const auto elapsed=now-start_;
        const Time initial=elapsed<duration_?duration_-elapsed:0;
        const Time tail=rotation_.until>now/ms?rotation_.until*ms-now:0;
        return std::max(initial,tail);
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
    double sample(geometry::Vec v,Time now,double seconds,const TurnTiming& timing,bool follow){
        if(!v.x&&!v.y)return release(now);
        double delta=advance(now);
        const Direction current{v.bearing(),v.length()};
        if(!previous_){
            // A new entry takes over from an unfinished turn at this instant.
            const double degrees=current.bearing>180?current.bearing-360:current.bearing;
            target_=degrees*units_per_degree_;
            start_=now;
            sent_=0;
            duration_=target_?timing.duration(degrees):0;
            if(!duration_)delta+=target_;
        }else if(follow){
            const double change=current.sweep_from(*previous_,seconds);
            delta+=rotation_.add(now,change)*units_per_degree_;
        }
        // Consume even a suppressed delta so the next sweep starts here.
        previous_=current;
        return delta;
    }
};
}
