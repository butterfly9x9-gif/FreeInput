#include "core/execution/session.h"

namespace mapper::core::execution {
Session::Session(Program p,behavior::GestureVisibility* sink,behavior::DigitalRuntime::Purpose purpose):program_(std::move(p)),inputs_(program_),timeline_(program_.timeline,purpose),outputs_(program_,sink){}

Time Session::next_rule()const{
    const auto a=timeline_.deadline().value_or(0),b=inputs_.deadline();
    return !a?b:!b?a:std::min(a,b);
}
bool Session::finishing_release()const{
    const auto& plan=program_.timeline;
    bool release=false;
    auto active=timeline_.recognized();
    for(size_t i=0;i<active.size();++i)if(active[i]){
        if(plan.inputs[i].gesture!=behavior::Gesture::Release)return false;
        release=true;
    }
    return release&&!timeline_.latched();
}
Time Session::deadline()const{
    const Time rule=next_rule();
    // A hint for the host, not another clock. Integrate once at the actual
    // wake-up time even if several suggested pointer ticks were missed.
    const auto delay=outputs_.pointer_delay(clock_);
    if(!delay||clock_>UINT64_MAX-delay)return rule;
    return rule?std::min(rule,clock_+delay):clock_+delay;
}
namespace {
double interval(std::optional<Time>& previous,Time current){
    const double dt=previous?(current-*previous)/1e9:0;
    previous=current;
    return dt;
}
}
void Session::tick(Time t,const behavior::Observation* f,std::optional<behavior::Cursor> cursor){
    outputs_.begin((t-clock_)/1e9);
    clock_=t;
    if(f&&!f->controls_only)report_=f->report();
    const double imu=f&&f->motion?interval(imu_,f->measurement):0;
    inputs_.update(program_,t,f,imu,timeline_,outputs_,gravity_available_,cursor);
    outputs_.compose(program_,inputs_,t,f,changes_);
}

void Session::reset(Time now){
    timeline_.disconnect(now,outputs_);
    outputs_.stop(program_,now,changes_);
    inputs_.disconnect(program_);
    segment_.reset();report_.reset();imu_.reset();sensor_segment_.reset();bias_.reset();
    clock_=now;
}
std::span<const behavior::Change> Session::stop(Time now){
    if(now<clock_)throw std::invalid_argument("time regression");
    changes_.clear();
    reset(now);
    return changes_;
}
std::span<const behavior::Change> Session::step(Time now,const behavior::Observation* f,
                                               std::optional<behavior::Cursor> cursor){
    if(now<clock_)throw std::invalid_argument("time regression");
    changes_.clear();
    behavior::Observation current;
    if(f){
        if(!f->controls_only&&segment_&&f->segment!=*segment_)reset(now);
        if(!f->controls_only&&report_&&f->report()<*report_)throw std::invalid_argument("measurement regression");
        if(!f->controls_only)segment_=f->segment;
        current=*f;
        if(f->motion){
            const bool restart=sensor_segment_&&*sensor_segment_!=f->sensor_segment();
            if(!restart&&imu_&&f->measurement<*imu_)throw std::invalid_argument("IMU regression");
            if(!restart&&imu_&&*imu_==f->measurement)current.motion=false;
        }
        f=&current;
    }
    // A real sample wins a tie with a deadline. A stop never replays
    // overdue gestures, and a timer can never re-integrate a gyro sample.
    for(Time due=next_rule();due&&due<now;due=next_rule())tick(due,nullptr);
    if(f&&f->motion){
        const bool restart=sensor_segment_&&*sensor_segment_!=f->sensor_segment();
        // A new zero must not integrate the previous interval or leave
        // filter/pose history in old units. Never disconnect unrelated inputs.
        const bool switched=imu_&&bias_!=f->gyro_bias;
        bias_=f->gyro_bias;
        if(restart||switched||(imu_&&f->measurement-*imu_>motion_gap)){
            imu_.reset();
            inputs_.reset_motion((restart||switched)?Inputs::MotionReset::NewSegment:Inputs::MotionReset::Gap);
        }
        sensor_segment_=f->sensor_segment();
    }
    tick(now,f,cursor);
    return changes_;
}
}
