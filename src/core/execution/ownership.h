#pragma once
#include "core/execution/program.h"

namespace mapper::core::execution {
// Resolve input ownership AFTER shaping and BEFORE gesture recognition.
// Same-layer fan-out stays intact. A higher layer shadows a subscription,
// never its entire action when there are alternative input bindings.
class InputOwnership {
    std::vector<Slot> highest_;
    std::vector<unsigned char> inputs_,actions_;
public:
    explicit InputOwnership(const Program& p):highest_(p.domain_count),
        inputs_(p.claims.size()),actions_(p.claims.empty()?0:p.timeline.actions){}
    void resolve(const Program& p,std::span<const unsigned char> candidates,
                 std::span<const int> channels,const behavior::DigitalRuntime& timeline){
        if(inputs_.empty())return;
        std::fill(highest_.begin(),highest_.end(),0);
        std::fill(actions_.begin(),actions_.end(),0);
        for(size_t i=0;i<inputs_.size();++i){
            const auto& claim=p.claims[i];
            const auto& rule=p.timeline.inputs[i];
            if(!claim.rank||!candidates[rule.action])continue;
            const int value=channels[rule.channel];
            if(rule.gesture==behavior::Gesture::Range&&!timeline.range_hit(Slot(i),value))continue;
            if(claim.spatial&&!value)continue;
            auto& rank=highest_[claim.domain];
            rank=std::max(rank,claim.rank);
        }
        for(size_t i=0;i<inputs_.size();++i){
            const auto& claim=p.claims[i];
            const auto action=p.timeline.inputs[i].action;
            inputs_[i]=candidates[action]&&claim.rank>=highest_[claim.domain];
            actions_[action]|=inputs_[i];
        }
    }
    bool enabled(Slot action)const{return actions_.empty()||actions_[action];}
    bool accepted(size_t input)const{return inputs_.empty()||inputs_[input];}
    std::span<const unsigned char> inputs()const{return inputs_;}
    std::span<const unsigned char> actions()const{return actions_;}
};
}
