#pragma once
#include "core/behavior/signals.h"
#include "core/behavior/surface.h"

namespace mapper::core::behavior {
class Session final:private Sink {
    const ExecutionPlan plan_;
    GestureVisibility& visibility_;
    DigitalRuntime timeline_;
    Signals signals_;
    std::vector<RouteState> states_;
    std::map<Slot,Surface> surfaces_;
    std::vector<unsigned char> direct_,wanted_,held_;
    std::map<Slot,PortMix> vectors_;
    std::vector<Change> changes_;
    std::vector<Finger> fingers_;
    Observation frame_;
    Vec velocity_,counts_;
    Time last_{};
    void emit(Event) override;
    void completed(Time,Slot) override;
    void process(Time,const Observation*,std::span<const int>,bool);
    Time next_rule()const;
public:
    Session(ExecutionPlan,GestureVisibility&);
    Time deadline()const;
    std::span<const Change> step(Time,const Observation*,std::span<const int>,bool);
};
}
