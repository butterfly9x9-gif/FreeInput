#pragma once
#include "core/behavior/plan.h"

namespace mapper::core::execution {
// Stick processors advance on physical reports, independently of the IMU clock.
// Directions and regions subscribe to the same result for this operation.
class StickScripts {
    filters::Chain chain;
    std::optional<behavior::Time> previous;
    stick_transform::Travel last{};
public:
    const filters::Chain& processors()const{return chain;}
    StickScripts(const filters::Requests& scripts,const filters::Factory* factory){
        chain.prepare(scripts,2,factory);
    }
    void reset(){
        if(previous)chain.reset();
        previous.reset();
        last={};
    }
    stick_transform::Travel sample(const behavior::Channel& c,const behavior::Observation& f){
        const auto& stick=*c.stick;
        const auto raw=c.source.pair(f);
        if(chain.empty())return stick.evaluate(raw);
        const auto now=f.report();
        if(previous&&now==*previous&&!f.controls_only)return last;
        if(previous&&now<*previous)reset();
        const double seconds=previous?(now-*previous)*1e-9:0;
        previous=now;
        using filters::Hook;
        const auto controls=c.controls?c.controls->read(f):filters::Controls{};
        auto run=[&](Hook h,geometry::Vec& point){
            filters::Vector value{point.x,point.y,0};
            auto skip=chain.apply(h,value,seconds,{},controls,filters::Target::Stick);
            if(value[0]!=point.x||value[1]!=point.y)point=stick.limit({value[0],value[1]});
            return skip;
        };
        auto point=stick.calibrated(raw);
        const auto dead=run(Hook::Deadzone,point);
        const auto response=stick.response(point,dead[0],dead[1]);
        auto output=response.position;
        const auto reduction=run(Hook::Reduction,output);
        output=response.reduce(output,reduction[0],reduction[1]);
        run(Hook::Output,output);
        return last={response.position,output};
    }
};
}
