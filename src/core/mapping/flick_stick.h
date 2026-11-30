#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <stdexcept>

namespace mapper::core::flick_stick {
struct Config {
    double engage{0.9},release{0.5};
    std::uint64_t max_gap_ns{100'000'000};
    bool snap_only{};
    bool tuned{}; // old compiled documents retain immediate/hysteretic behavior
    double snap_tightness{.8},sweep_tightness{.7},release_speed{2.5};
    double inner{.5},outer{.9};
    void validate() const {
        if(!std::isfinite(engage)||!std::isfinite(release)||release<0||engage>1||release>=engage||!max_gap_ns)
            throw std::invalid_argument("flick needs 0 <= release < engage <= 1 and a positive liveness gap");
        if(!std::isfinite(snap_tightness+sweep_tightness+release_speed+inner+outer)||
           snap_tightness<0||snap_tightness>1||sweep_tightness<0||sweep_tightness>1||release_speed<0||release_speed>100||inner<0||inner>=outer||outer>1)
            throw std::invalid_argument("invalid flick smoothing/range settings");
    }
};
// Finite, angle-conserving ramps. Native sample timestamps drive all progress;
// no UI polling cadence, platform clocks, threads or OS input in this module.
struct AngleRamp {
    double pending{},remaining{};
    void add(double angle,double seconds) noexcept {if(angle){pending+=angle;remaining=std::max(remaining,seconds);}}
    double step(double dt) noexcept {
        if(!pending)return 0;
        if(remaining<=dt || remaining<=1e-9){const auto out=pending;pending=remaining=0;return out;}
        const auto out=pending*dt/remaining;pending-=out;remaining-=dt;return out;
    }
};
class Engine {
public:
    void reset() noexcept {active_=armed_=initialized_=false;previous_=radius_=0;time_=0;snap_={};sweep_={};}
    double impulse(const Config& c,double angle,std::uint64_t time) noexcept {
        if(!c.tuned)return angle;
        const auto dt=clock(c,time);
        snap_.add(angle,.2*std::pow(1-c.snap_tightness,2));
        return snap_.step(dt)+sweep_.step(dt);
    }
    double update(const Config& c,std::array<double,2> v,std::uint64_t time,bool valid=true) noexcept {
        if(!valid||!std::isfinite(v[0])||!std::isfinite(v[1])){reset();return 0;}
        const auto dt=clock(c,time);
        const double radius=std::hypot(v[0],v[1]);
        if(!c.tuned){
            if(radius<=c.release){active_=false;armed_=true;return 0;}
            if(!armed_)return 0;
            const double angle=std::atan2(v[0],-v[1]);
            if(!active_){if(radius<c.engage)return 0;active_=true;previous_=angle;return angle;}
            const double delta=std::remainder(angle-previous_,2*std::numbers::pi);previous_=angle;return delta;
        }
        const auto inward=dt>0?std::max(0.,(radius_-radius)/dt):0.;radius_=radius;
        if(radius<=c.inner){active_=false;armed_=true;}
        else if(armed_){
            const auto angle=std::atan2(v[0],-v[1]);
            if(!active_){
                active_=true;previous_=angle;
                const auto speed=.15+.85*std::clamp((radius-c.inner)/(c.outer-c.inner),0.,1.);
                snap_.add(angle,.2*std::pow(1-c.snap_tightness,2)/speed);
            }else{
                const auto suppression=c.release_speed>0?std::clamp(inward/c.release_speed,0.,1.):0.;
                if(!c.snap_only)sweep_.add(std::remainder(angle-previous_,2*std::numbers::pi)*(1-suppression),.12*std::pow(1-c.sweep_tightness,2));
                previous_=angle;
            }
        }
        return snap_.step(dt)+sweep_.step(dt);
    }
private:
    double clock(const Config& c,std::uint64_t time) noexcept {
        if(initialized_&&(time<time_||time-time_>c.max_gap_ns))reset();
        const auto dt=initialized_?double(time-time_)/1e9:0.;time_=time;initialized_=true;return dt;
    }
    bool active_{},armed_{},initialized_{};
    double previous_{},radius_{};
    std::uint64_t time_{};
    AngleRamp snap_,sweep_;
};
} // namespace mapper::core::flick_stick
