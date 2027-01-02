#pragma once
#include "core/execution/program.h"
#include "core/behavior/condition_state.h"
#include "core/behavior/cursor.h"

namespace mapper::core::execution {
// Sources are independent of mapped outputs. One system observation applies
// to every layer in the same evaluation, even without a new device report.
class LayerSelection {
    using Cursor=behavior::Cursor;
    Cursor cursor_{};
    struct Switch {
        std::vector<behavior::ConditionState> tests;
        bool latched{},cursor_latched{},active{};
    };
    Time due_{};
    std::vector<Switch> states_;
    std::vector<unsigned char> enabled_,inputs_,processors_,previous_;
    void resolve(const Program& p){
        // Layer zero has exactly one condition: no explicit layer is active.
        // Every active layer keeps all of its own subscriptions, including
        // simultaneous bindings to the same action or physical control.
        const bool base=std::none_of(states_.begin(),states_.end(),[](const Switch& s){return s.active;});
        for(size_t i=0;i<enabled_.size();++i){
            const auto layer=p.action_layers[i];
            enabled_[i]=layer?states_[layer-1].active:base;
        }
        std::fill(processors_.begin(),processors_.end(),0);
        for(size_t i=0;i<inputs_.size();++i){
            inputs_[i]=enabled_[p.timeline.inputs[i].action];
            if(inputs_[i])processors_[p.subscriptions[i].processor]=1;
        }
    }
public:
    explicit LayerSelection(const Program& p):states_(p.layers.size()){
        if(states_.empty())return;
        inputs_.resize(p.subscriptions.size());
        enabled_.resize(p.timeline.actions);
        processors_.resize(p.processors.size());
        for(size_t i=0;i<states_.size();++i)states_[i].tests.resize(p.layers[i].triggers.size());
        resolve(p);
        previous_=processors_;
    }
    void reset(const Program& p){
        if(states_.empty())return;
        for(auto& state:states_){
            state.active=state.latched=state.cursor_latched=false;
            std::fill(state.tests.begin(),state.tests.end(),behavior::ConditionState{});
        }
        cursor_=Cursor::Unavailable;
        due_=0;
        resolve(p);
    }
    Time deadline()const{return due_;}
    bool transitioned(Slot i)const{return previous_[i]!=processors_[i];}
    bool update(const Program& p,Time now,const behavior::Observation* f,bool reports,
                std::span<const unsigned char> gates,std::optional<Cursor> cursor={}){
        using Event=behavior::Condition::Event;
        using Signal=behavior::ConditionSource::Signal;
        const bool baseline=cursor_==Cursor::Unavailable;
        if(cursor)cursor_=*cursor;
        due_=0;
        bool changed=false;
        for(size_t i=0;i<states_.size();++i){
            auto& state=states_[i];
            const auto& rules=p.layers[i].triggers;
            bool enter=false,cursor_enter=false,exit=false,held=false;
            if(cursor_==Cursor::Unavailable)state.cursor_latched=false;
            for(size_t j=0;j<rules.size();++j){
                auto& test=state.tests[j];
                const auto& item=rules[j];
                const auto& c=item.input;
                bool level=test.down;
                if(c.cursor()){
                    if(cursor_==Cursor::Unavailable){test={};continue;}
                    level=cursor_==(c.signal==Signal::CursorVisible?Cursor::Visible:Cursor::Hidden);
                    // The first valid reading restores continuous conditions
                    // without fabricating an edge. Window switches keep this baseline.
                    if(baseline&&c.rule.event!=Event::Hold)test.down=level;
                }else if(c.signal==Signal::Reports)level=reports;
                else if(c.signal==Signal::Enabled)level=reports&&gates[*item.motion];
                else if(f&&!(f->controls_only&&c.signal==Signal::Contact))level=c.inside(*f,test.down);
                const bool fired=test.update(c.rule,level,now);
                if(fired){
                    if(c.rule.exit||(c.rule.event==Event::Toggle&&state.active))exit=true;
                    else if(c.rule.event!=Event::Hold){
                        if(c.cursor())cursor_enter=true;
                        else enter=true;
                    }
                }
                held|=test.holding;
            }
            // Evaluate all edges against one previous state. Simultaneous
            // toggles count once. An exit also disarms outstanding long presses.
            if(exit){
                for(auto& test:state.tests)test.cancel();
                state.latched=state.cursor_latched=held=false;
            }else{
                state.latched|=enter;
                state.cursor_latched|=cursor_enter;
            }
            const bool next=state.latched||state.cursor_latched||held;
            changed|=state.active!=next;
            state.active=next;
            for(const auto& test:state.tests)
                if(test.due&&(!due_||test.due<due_))due_=test.due;
        }
        if(changed){previous_=processors_;resolve(p);}
        return changed;
    }
    std::span<const unsigned char> enabled()const{return enabled_;}
    std::span<const unsigned char> inputs()const{return inputs_;}
    bool processing(Slot i)const{return states_.empty()||processors_[i];}
    bool running(size_t i)const{return states_.at(i).active;}
};
}
