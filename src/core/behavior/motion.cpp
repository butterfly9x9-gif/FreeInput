#include "core/behavior/signals.h"

namespace mapper::core::behavior {
Signal MotionState::expire(Time now){
    deadline=0;
    Signal s;
    for(auto& g:gestures){
        g.expire(now);
        deadline=earlier(deadline,g.deadline());
        s.pressed|=g.output();
    }
    return s;
}
std::optional<Signal> MotionState::update(const Motion& c,const Observation& f,double dt,Time now){
    const auto sample=pipeline.process(c,f,dt);
    if(!sample.enabled){gestures={};deadline=0;return Signal{};}
    if(!sample.fresh){
        if(c.mode==Motion::Mode::Pose)return expire(now);
        return std::nullopt;
    }
    if(c.mode==Motion::Mode::Raw)return Signal{{sample.body[1],sample.body[0]},0,true,true};
    if(c.mode==Motion::Mode::Pose){
        for(auto& rule:c.poses){
            auto& g=gestures[rule.index];
            g.expire(now);
            std::array<float,3> w{};
            w[rule.index/2]=float(sample.shaped[rule.index/2]*rad);
            if(sample.seconds>0)g.advance(rule.config,w,sample.seconds,now);
        }
        return expire(now);
    }
    return Signal{sample.plane,0,true};
}
}
