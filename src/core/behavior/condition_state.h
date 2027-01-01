#pragma once
#include "core/behavior/condition.h"

namespace mapper::core::behavior {
struct ConditionState {
    bool down{},holding{},armed{};
    Time due{};
    bool update(const Condition& rule,bool level,Time now){
        using Event=Condition::Event;
        const auto edge=down!=level;
        down=level;
        const auto next=now>UINT64_MAX-rule.duration?UINT64_MAX:now+rule.duration;
        switch(rule.event){
        case Event::Toggle:case Event::Press:return edge&&level;
        case Event::Release:return edge&&!level;
        case Event::Double:
            // Count from the first release to the second press (inclusive).
            if(edge&&level){
                const bool hit=due&&now<=due;
                due=0;armed=!hit;
                return hit;
            }
            if(edge&&armed){due=next;armed=false;}
            if(due&&now>=due)due=0;
            return false;
        case Event::Long:case Event::Hold:
            if(!level){due=0;holding=false;return false;}
            if(edge)due=next;
            if((!edge&&!due)||now<due)return false;
            due=0;
            if(rule.event==Event::Hold)holding=true;
            return true;
        }
        return false;
    }
    // Keep the sampled level so an explicit exit cannot immediately retrigger.
    void cancel(){due=0;holding=armed=false;}
};
}
