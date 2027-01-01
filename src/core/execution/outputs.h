#pragma once
#include "core/execution/inputs.h"
#include "core/behavior/surface.h"

namespace mapper::core::execution {
// One contribution per output binding, before any physical port is shared.
struct Contribution {
    bool active{},rising{};
    int notches{};
    unsigned directions{};
    Vec velocity{},counts{};
    std::optional<behavior::Change> pad;
};
class Outputs final:public behavior::Sink {
    // Direction turns and synthesized motion both need the interval between
    // control reports, independent of IMU samples and host wake-ups.
    struct ControlClock {
        std::optional<Time> report,arrival;
        Vec vector{};
        bool manual{};
        std::optional<double> sample(const behavior::Observation&,Time,Vec);
    };
    struct State {
        behavior::RouteState route;
        Contribution value;
        std::optional<Slot> direction_source;
        bool pulse{};
        ControlClock clock;
    };
    std::vector<State> states_;
    std::vector<behavior::PortMix> pads_;
    std::vector<unsigned char> held_,wanted_;
    std::map<Slot,behavior::Surface> surfaces_;
    std::vector<behavior::Finger> fingers_;
    Vec residual_;
    behavior::GestureVisibility* visibility_;
    void completed(Time,Slot) override;
    void emit(behavior::Event) override;
    void transform(State&,const Destination&,const Inputs&,const Program&,Time,
                   const behavior::Observation*,bool);
public:
    explicit Outputs(const Program&,behavior::GestureVisibility*);
    Time pointer_delay(Time now)const;
    void begin(double seconds);
    void compose(const Program&,const Inputs&,Time,const behavior::Observation*,
                 std::vector<behavior::Change>&);
    void stop(const Program&,Time,std::vector<behavior::Change>&);
    const Contribution& contribution(size_t i)const{return states_.at(i).value;}
};
}
