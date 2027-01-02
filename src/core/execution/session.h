#pragma once
#include "core/execution/outputs.h"

namespace mapper::core::execution {
// One session per stream. Preview may borrow const views until the next
// step; editing a draft creates a different session, even for the same plan.
class Session {
    const Program program_;
    Inputs inputs_;
    behavior::DigitalRuntime timeline_;
    Outputs outputs_;
    std::optional<Time> segment_,report_,imu_,sensor_segment_;
    std::optional<behavior::Triple> bias_;
    Time clock_{};
    bool gravity_available_{true};
    std::vector<behavior::Change> changes_;
    Time next_rule()const;
    void tick(Time,const behavior::Observation*,std::optional<behavior::Cursor> ={});
    void reset(Time);
public:
    explicit Session(Program,behavior::GestureVisibility* =nullptr,
                     behavior::DigitalRuntime::Purpose=behavior::DigitalRuntime::Purpose::Mapping);
    const Program& program()const{return program_;}
    const Inputs& inputs()const{return inputs_;}
    const Outputs& outputs()const{return outputs_;}
    void set_gravity_available(bool available){gravity_available_=available;}
    bool finishing_release()const;
    Time deadline()const;
    std::span<const behavior::Change> step(Time,const behavior::Observation* =nullptr,
                                           std::optional<behavior::Cursor> ={});
    std::span<const behavior::Change> stop(Time);
};
}
