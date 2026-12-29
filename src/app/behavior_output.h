#pragma once
#include "core/behavior/session.h"
#include "app/gesture_visibility.h"

namespace mapper::app {
// Gesture deadlines are source time. Visibility begins only once the sink
// accepts the batch. Retain the route, never an entire shared device port.
class DeliveredSession final {
    using Time=core::behavior::Time;
    GestureHolds visibility_;
    core::behavior::Session session_;
public:
    explicit DeliveredSession(core::behavior::ExecutionPlan plan):session_(std::move(plan),visibility_){}
    DeliveredSession(const DeliveredSession&)=delete;
    DeliveredSession& operator=(const DeliveredSession&)=delete;
    Time deadline()const{
        return core::behavior::earlier(session_.deadline(),visibility_.deadline());
    }
    void delivered(Time at){visibility_.delivered(at);}
    template<class Submit>
    void step(Time now,const core::behavior::Observation* frame,std::span<const int> manual,bool stop,Submit submit){
        if(stop){
            visibility_.clear(now);
        }else visibility_.expire(now);
        for(const auto& change:session_.step(now,frame,manual,stop))submit(change);
    }
};
}
