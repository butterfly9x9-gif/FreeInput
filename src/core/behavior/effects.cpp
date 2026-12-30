#include "core/behavior/effects.h"
#include <algorithm>

namespace mapper::core::behavior {
Time Effects::deadline(Time after)const{
    Time next=0;
    for(const auto& e:states_)if(e.active&&e.next>after&&(!next||e.next<next))next=e.next;
    return next;
}
void Effects::release(Time t,Sink& sink){
    for(Slot i=0;i<held_.size();i++)if(held_[i])sink.emit({t,i,false,0});
    std::fill(held_.begin(),held_.end(),0);
    std::fill(states_.begin(),states_.end(),State{});
}
void Effects::apply(Time t,std::span<const Output> outputs,std::span<const unsigned char> actions,
                    std::span<const unsigned char> completed,Sink& sink,std::span<const unsigned char> enabled){
    constexpr Time second=1000*ms;
    std::fill(desired_.begin(),desired_.end(),0);
    for(Slot i=0;i<outputs.size();i++){
        const auto& o=outputs[i];
        auto& e=states_[i];
        if(!enabled.empty()&&!enabled[o.action]){e={};continue;}
        if(completed[o.action]&&!o.latch&&!o.notches)sink.completed(t,o.target);
        const bool signal=actions[o.action]!=0;
        bool active=o.latch ? (signal && !e.previous ? !e.active : e.active) : signal;
        e.previous=signal;
        if(!active){e.active=false;e.next=0;continue;}
        const bool edge=!e.active || (e.next && e.next<=t);
        if(!e.active){e.active=true;e.start=t;e.phase=0;}
        else if(edge)++e.phase;
        if(edge && o.hz){
            const auto rate=o.notches?o.hz:2*o.hz;
            const auto phase=e.phase+1;
            // Derive each edge from the start, avoiding accumulated rounding.
            const Time delay=(phase/rate)*second+(phase%rate)*second/rate;
            e.next=delay>UINT64_MAX-e.start?UINT64_MAX:e.start+delay;
        }
        if(o.notches) {
            if(edge)sink.emit({t,o.target,false,o.notches});
        }else if(e.phase%2==0)desired_[o.target]=1;
    }
    for(Slot i=0;i<held_.size();++i)
        if(held_[i]!=desired_[i])sink.emit({t,i,desired_[i]!=0,0});
    held_.swap(desired_);
}
}
