#pragma once
#include "core/execution/layers.h"
#include "core/execution/ownership.h"
#include "core/behavior/motion.h"
#include "core/execution/stick_scripts.h"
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
    Time sensor_until_{};
    std::vector<unsigned char> gates_,watched_;
    // Re-evaluate newly enabled processors on a timer without retaining host
    // spans or pretending another IMU sample or touch displacement arrived.
    struct HeldControls {
        std::vector<int> keys,axes,hats;
        std::vector<behavior::Finger> fingers;
        Time report{};
        void store(const behavior::Observation& f){
            keys.assign(f.keys.begin(),f.keys.end());
            axes.assign(f.axes.begin(),f.axes.end());
            hats.assign(f.hats.begin(),f.hats.end());
            if(!f.controls_only){
                fingers.assign(f.fingers.begin(),f.fingers.end());
                report=f.report();
            }
        }
        behavior::Observation snapshot()const{
            behavior::Observation f;
            f.keys=keys;f.axes=axes;f.hats=hats;f.fingers=fingers;
            f.motion=false;f.measurement=report;f.report_time=report;
            return f;
        }
    } held_;
    std::vector<std::unique_ptr<behavior::MotionPipeline>> filters_;
    std::vector<std::unique_ptr<StickScripts>> scripts_;
    std::vector<std::optional<posture::State>> detectors_;
    // A physical contact lasts until lift or disconnect, independently of
    // which actions subscribe to its region at a given instant.
    struct Surface {
        Slot processor;
        behavior::TouchState tracker;
        std::optional<Slot> cycle;
    };
    std::vector<behavior::SwipeCycle> swipe_cycles_;
    std::vector<unsigned> directions_;
    std::vector<Surface> surfaces_;
    void sample_surfaces(const Program&,const behavior::Observation*,Time);
    std::vector<int> channels_;
    std::vector<behavior::Signal> levels_;
    std::vector<Sample> samples_;
    std::vector<Value> values_;
    std::vector<geometry::Regions::State> ranges_;
    void observe(const Program&,const behavior::Observation&,double,Time,bool gravity_available,bool transition=false);
public:
    explicit Inputs(const Program&);
    void disconnect(const Program&);
    bool enabled(Slot i)const{return ownership_.enabled(i);}
    bool accepted(Slot i)const{return ownership_.accepted(i);}
    bool running(size_t i)const{return layers_.running(i);}
    enum class MotionReset { Gap, NewSegment };
    void reset_motion(MotionReset);
    Time deadline()const;
    void update(const Program&,Time,const behavior::Observation*,double,behavior::DigitalRuntime&,behavior::Sink&,
                bool gravity_available=true,std::optional<behavior::Cursor> cursor={});
    const auto& detector(size_t i)const{return detectors_.at(i);}
    std::span<const Sample> samples()const{return samples_;}
    void readings(size_t index,auto emit)const{
        if(filters_.at(index))filters_[index]->readings(emit);
        if(scripts_.at(index))emit(2,scripts_[index]->processors());
    }
    std::span<const Value> values()const{return values_;}
};
}
