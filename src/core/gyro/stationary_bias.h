#pragma once
#include "core/gyro/calibration.h"
#include "core/geometry/vector.h"

namespace mapper::core::gyro_calibration {
// One connection, one sensor clock. Rates enter in rad/s. Only the resulting
// offset (deg/s) leaves the estimator, never a corrected physical report.
using Rates=std::array<double,3>;
enum class Phase { Unavailable,Idle,Collecting,Ready,Failed,Observing };
struct Estimate {
    Phase phase{Phase::Idle};
    std::optional<Rates> offset;
    size_t samples{};
};
class StationaryBias {
    ZeroRateBias estimator_;
    Estimate state_;
    using Time=std::uint64_t;
    static constexpr Time ms=1'000'000;
    static constexpr double rad=geometry::rad;
    Time start_{},last_{},segment_{},arrival_{},block_start_{};
    std::optional<Time> retry_at_;
    Rates sum_{};
    size_t count_{};
    bool seen_{};
    std::optional<Rates> gravity_;
    static double norm(const Rates& v){return std::hypot(v[0],v[1],v[2]);}
    void reset_window(){
        estimator_.clear();seen_=false;gravity_.reset();sum_={};count_=0;retry_at_.reset();
    }
    void reject(){
        const bool requested=manual();
        reset_window();
        state_.phase=requested?Phase::Failed:Phase::Idle;
    }
    // Low variance alone would learn a steady turn as bias. Bound both the
    // instantaneous motion and the final mean. Tilt also has an independent
    // gravity check. Yaw about gravity is unobservable from acceleration.
    bool quiet(const Rates& w,const Rates& a,Time t){
        if(!(norm(w)<=.65*rad))return false;
        // A slow sweep followed by a return can have zero ten-second
        // mean. Require short intervals to be independently quiet as well.
        if(!count_)block_start_=t;
        for(unsigned i=0;i<3;++i)sum_[i]+=w[i];
        ++count_;
        if(t-block_start_>=1000*ms){
            if(norm(sum_)>.2*rad*count_)return false;
            count_=0;sum_={};
        }
        const auto g=norm(a);
        if(g==0)return !gravity_; // gyro-only source
        if(!(std::abs(g-9.80665)<.25))return false;
        if(!gravity_)gravity_=a;
        const auto& ref=*gravity_;
        return std::hypot(a[0]-ref[0],a[1]-ref[1],a[2]-ref[2])<.095;
    }
public:
    const Estimate& status()const{return state_;}
    bool manual()const{return state_.phase==Phase::Collecting;}
    bool needed()const{return manual()||!state_.offset;}
    void disconnect(){reset_window();state_={};}
    void interrupt(){
        if(manual()||state_.phase==Phase::Observing)reject();
    }
    void begin(Time now){
        reset_window();estimator_.recalibrate();start_=now;
        state_.phase=Phase::Collecting;
    }
    // A monitor and a mapping session have independent time origins. Carry
    // only a finished estimate, never compare samples across the handoff.
    void handoff(Time now){
        if(manual())begin(now);
        else interrupt();
    }
    void advance(Time now){
        if(manual()&&now>=start_&&now-start_>=5000*ms)reject();
        else if(seen_&&now>arrival_&&now-arrival_>250*ms)interrupt();
    }
    void sample(const Rates& rate,const Rates& accel,Time measurement,Time segment,Time now){
        if(!needed())return;
        if(manual()&&now<start_)return;
        const bool requested=manual();
        advance(now);
        if(!needed()||(requested&&!manual()))return;
        if(state_.phase==Phase::Failed){
            // Leave the failure visible before a new automatic attempt.
            if(!retry_at_)retry_at_=now+2500*ms;
            if(now<*retry_at_)return;
            state_.phase=Phase::Idle;
        }
        if(seen_){
            if(segment==segment_&&measurement==last_)return;
            if(segment!=segment_||measurement<last_||measurement-last_>250*ms){
                interrupt();
                return;
            }
        }
        if(manual()){
            if(!(norm(rate)<=5*rad)){reject();return;}
        }else{
            if(!quiet(rate,accel,measurement)){interrupt();return;}
            state_.phase=Phase::Observing;
        }
        seen_=true;arrival_=now;last_=measurement;segment_=segment;
        estimator_.consume({}, {float(rate[0]),float(rate[1]),float(rate[2])},
            input::SensorMeasurementTime{measurement,segment},now,1,0);
        for(const auto& event:estimator_.take_events()){
            if(event.status==Status::Failed){reject();break;}
            if(event.status!=Status::Ready)continue;
            if(!manual()&&norm(event.bias)>.15*rad){reject();break;}
            auto dps=event.bias;
            for(auto& component:dps)component/=rad;
            state_={Phase::Ready,dps,event.samples};
            reset_window();
            break;
        }
    }
};
}
