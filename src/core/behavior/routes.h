#pragma once
#include "core/behavior/target.h"
#include <memory>
#include <optional>
#include "core/gyro/quaternion_motion/aim_matched_imu.h"
#include "core/behavior/direction_turn.h"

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
// Timer wakes, motion samples and direction reports have independent clocks.
struct MouseTick {
    bool fresh{};
    double rate_seconds{},direction_seconds{};
};
struct RouteState {
    bool active{},edge{},was_active{};
    std::optional<Vec> previous;
    std::unique_ptr<DirectionTurn> turn;
    std::unique_ptr<quaternion_motion::MatchedTrajectory> synthesis;
    double release_direction(Time);
    Vec mouse(const Route&,const ActionSignal&,Time,MouseTick);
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
