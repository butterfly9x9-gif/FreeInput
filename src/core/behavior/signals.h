#pragma once
#include "core/behavior/plan.h"
#include "core/touch/contact.h"
#include "core/behavior/motion.h"
#include <map>

namespace mapper::core::behavior {
inline Time earlier(Time a,Time b){return !a?b:!b?a:std::min(a,b);}
struct MotionState {
    MotionPipeline pipeline;
    std::array<posture::State,6> gestures;
    Time deadline{};
    Signal expire(Time);
    std::optional<Signal> update(const Motion&,const Observation&,double dt,Time now);
};
class Signals {
    std::vector<Signal> channels_;
    std::vector<ActionSignal> actions_;
    std::vector<int> samples_;
    std::vector<geometry::Regions::State> ranges_;
    std::map<Slot,MotionState> motion_;
    std::map<Slot,TouchState> touch_;
    struct SampleClock {
        Time last{},segment{};
        double observe(const Observation& f){
            double dt=last&&segment==f.segment&&f.measurement>last?
                std::min(.05,(f.measurement-last)/1e9):0;
            segment=f.segment;
            last=f.measurement;
            return dt;
        }
    };
    SampleClock imu_,reports_;
    Time due_{};
    void set(Slot,const Channel&,Signal);
public:
    explicit Signals(const ExecutionPlan&);
    Time deadline()const{return due_;}
    double interval{},report_interval{};
    std::span<const int> observe(const ExecutionPlan&,Time,const Observation*,std::span<const int>,double);
    std::span<const ActionSignal> combine(const ExecutionPlan&,std::span<const unsigned char>);
};
}
