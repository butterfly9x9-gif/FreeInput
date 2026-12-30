#pragma once
#include "core/behavior/clock.h"
#include <span>
#include <vector>

namespace mapper::core::behavior {
struct Output {
    Slot action, target;
    bool latch{};
    unsigned hz{}; // zero means continuous
    int notches{}; // nonzero denotes wheel impulses
};
struct Event {
    Time at;
    Slot target;
    bool down;
    int notches;
};
struct Sink {
    virtual void emit(Event) = 0;
    // A completed gesture has no physical release edge. The output layer
    // may have to keep it visible after recognition has ended.
    virtual void completed(Time,Slot) {}
    virtual ~Sink() = default;
};

// Accept only action levels and completion edges. No physical inputs,
// gestures, controllers or action history participate in output timing.
class Effects {
    struct State {
        bool previous{}, active{};
        Time start{}, next{}, phase{};
    };
    std::vector<State> states_;
    std::vector<unsigned char> held_,desired_;
public:
    Effects()=default;
    Effects(std::size_t bindings,Slot targets):states_(bindings),held_(targets),desired_(targets){}
    void apply(Time,std::span<const Output>,std::span<const unsigned char> active,
               std::span<const unsigned char> completed,Sink&,std::span<const unsigned char> enabled={});
    void release(Time,Sink&);
    Time deadline(Time after)const;
    bool latched(std::span<const Output> effects)const noexcept {
        for(std::size_t i=0;i<states_.size();++i)
            if(effects[i].latch&&states_[i].active)return true;
        return false;
    }
};
}
