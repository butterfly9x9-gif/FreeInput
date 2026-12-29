#pragma once
#include "core/behavior/target.h"
#include <memory>
#include <optional>
#include "core/gyro/quaternion_motion/aim_matched_imu.h"
#include "core/mapping/flick_stick.h"

namespace mapper::core::behavior {
// Output ownership is decided before composing shared buttons, pads and contacts.
// The application supplies delivery timing without exposing a device to Core.
struct GestureVisibility {
    virtual void retain(Time,Slot)=0;
    virtual bool retained(Slot)const=0;
    virtual ~GestureVisibility()=default;
};
struct Change {
    Time at{};
    Slot port{};
    bool down{};
    int notches{};
    Vec value{};
    bool motion{},click{},surface{};
    Triple gyro{},accel{};
    std::array<std::optional<Finger>,2> contacts{};
    Time measurement{},segment{};
    double matched_interval{};
};

class Surface;
struct RouteState {
    bool active{},edge{},was_active{};
    std::optional<Vec> previous;
    std::optional<flick_stick::Engine> turn;
    std::unique_ptr<quaternion_motion::MatchedTrajectory> synthesis;
    double flick(Vec,Time,bool);
    Vec mouse(const Route&,const ActionSignal&,Time,double,bool);
    void touch(Slot,const Route&,Surface&,Signal,std::span<const Finger>,bool);
    Change pad(const Route&,const ActionSignal&,const Observation&,Time,double);
};
// Each physical port has one winner per tick. A live sample outranks
// release. Native IMU packets own the whole measurement, including gravity.
struct PortMix {
    std::optional<Change> value;
    bool native{};
    void reserve_native(){native=true;value.reset();}
    void offer(Change,bool raw=false);
};
}
