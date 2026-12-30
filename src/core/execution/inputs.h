#pragma once
#include "core/execution/layers.h"
#include "core/execution/ownership.h"
#include "core/behavior/motion.h"
#include "core/touch/contact.h"

namespace mapper::core::execution {
// A sample cannot describe motion across a stream break. Host silence and
// gaps in device measurement time are checked on their own clocks.
inline constexpr Time motion_gap=250*behavior::ms;
struct Sample {
    Time advances{},velocity_until{};
    std::optional<Time> surface_report;
    behavior::MotionSample motion;
    stick_transform::Travel travel;
    behavior::Signal surface;
    double scalar{};
};
struct Value {
    bool active{},rising{},falling{};
    behavior::Signal level;
};
class Inputs {
    LayerSelection layers_;
    InputOwnership ownership_;
    Time motion_until_{};
    std::vector<std::unique_ptr<behavior::MotionPipeline>> filters_;
    std::vector<std::optional<posture::State>> detectors_;
    std::map<Slot,behavior::TouchState> contacts_;
    std::vector<int> channels_;
    std::vector<behavior::Signal> levels_;
    std::vector<Sample> samples_;
    std::vector<Value> values_;
    void observe(const Program&,const behavior::Observation&,double,Time,bool gravity_available);
public:
    explicit Inputs(const Program&);
    void disconnect(const Program&);
    bool enabled(Slot i)const{return ownership_.enabled(i);}
    bool running(size_t i)const{return layers_.running(i);}
    enum class MotionReset { Gap, NewSegment };
    void reset_motion(MotionReset);
    Time deadline()const;
    void update(const Program&,Time,const behavior::Observation*,double,behavior::DigitalRuntime&,behavior::Sink&,
                bool gravity_available=true);
    const auto& detector(size_t i)const{return detectors_.at(i);}
    std::span<const Sample> samples()const{return samples_;}
    std::span<const Value> values()const{return values_;}
};
}
