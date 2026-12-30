#pragma once
#include "core/execution/program.h"

namespace mapper::core::execution {
// One selector per logical stream. Trigger sources always come from the raw
// observation. A variant cannot consume, disable or recursively trigger itself.
class LayerSelection {
    struct Switch { bool held{},active{}; };
    std::vector<Switch> states_;
    std::vector<Slot> selected_;
    std::vector<unsigned char> enabled_,processors_;
    void resolve(const Program& p){
        std::fill(selected_.begin(),selected_.end(),0);
        // An explicit edit always takes precedence over a projected sibling.
        for(size_t n=states_.size();n;--n)
            if(states_[n-1].active)
                for(auto group:p.layers[n-1].peers)selected_[group]=Slot(n);
        for(size_t n=states_.size();n;--n)
            if(states_[n-1].active)
                for(auto group:p.layers[n-1].groups)selected_[group]=Slot(n);
        for(size_t i=0;i<enabled_.size();++i)
            enabled_[i]=selected_[p.action_groups[i]]==p.action_layers[i];
        std::fill(processors_.begin(),processors_.end(),0);
        for(size_t i=0;i<p.subscriptions.size();++i)
            if(enabled_[p.timeline.inputs[i].action])processors_[p.subscriptions[i].processor]=1;
    }
public:
    explicit LayerSelection(const Program& p):states_(p.layers.size()){
        if(states_.empty())return;
        selected_.resize(p.timeline.actions);
        enabled_.resize(p.timeline.actions);
        processors_.resize(p.processors.size());
        resolve(p);
    }
    void reset(const Program& p){
        if(states_.empty())return;
        std::fill(states_.begin(),states_.end(),Switch{});
        resolve(p);
    }
    void update(const Program& p,const behavior::Observation& f){
        bool changed=false;
        for(size_t i=0;i<states_.size();++i){
            auto& state=states_[i];
            const auto& rule=p.layers[i];
            const auto amount=rule.trigger.pair(f).length();
            const bool down=amount>=(state.held?rule.leave:rule.enter);
            if(down==state.held)continue;
            state.held=down;
            if(rule.toggle&&!down)continue;
            state.active=rule.toggle?!state.active:down;
            changed=true;
        }
        if(changed)resolve(p);
    }
    std::span<const unsigned char> enabled()const{return enabled_;}
    bool processing(Slot i)const{return states_.empty()||processors_[i];}
    bool running(size_t i)const{return states_.at(i).active;}
};
}
