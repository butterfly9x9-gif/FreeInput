#pragma once
#include "core/behavior/routes.h"
#include "output/synthetic_hold.h"

namespace mapper::app {
class GestureHolds final : public core::behavior::GestureVisibility {
    using Time=core::behavior::Time;
    using Slot=core::behavior::Slot;
    output::SyntheticHolds holds_;
    std::vector<std::uint64_t> pending_;
    std::uint64_t occurrence_{};
    void retain(Time at,Slot target)override{
        holds_.request(++occurrence_,0,target,at);
        pending_.push_back(occurrence_);
    }
    bool retained(Slot target)const override{return holds_.size()&&holds_.holds(target);}
public:
    Time deadline()const{return holds_.deadline().value_or(0);}
    void clear(Time now){holds_.clear(now);pending_.clear();}
    void expire(Time now){holds_.expire(now);}
    void delivered(Time at){
        for(auto id:pending_)holds_.delivered(id,at);
        pending_.clear();
    }
};
}
