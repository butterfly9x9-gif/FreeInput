#pragma once
#include "core/behavior/clock.h"
#include "core/geometry/vector.h"
#include "core/geometry/contact.h"
#include <array>
#include <span>
#include <optional>

namespace mapper::core::behavior {
using geometry::Vec;
struct Signal {
    Vec v;
    unsigned directions{};
    bool angular{},pressed{},touch_click{};
    // Maintaining a relative contact is independent of motion activation.
    bool touching{};
    Vec absolute{},displacement{};
    bool active() const {return v.length()>1e-8||pressed||directions;}
};
// Keep the IMU clock and units separate from physical travel until the
// destination has projected both contributions into the same units.
struct ActionSignal {
    Signal control;
    Signal rate;
    Vec degrees{};
    void include(Signal);
    void include_turns(Vec turns);
};
inline bool stronger(Vec a,Vec b){
    const double x=a.length(),y=b.length();
    return x!=y?x>y:a.x!=b.x?a.x>b.x:a.y>b.y;
}
using Finger=geometry::Contact;
using Triple=std::array<double,3>;
struct Observation {
    Time measurement{};
    std::span<const int> keys,axes,hats;
    Triple gyro{},accel{};
    std::span<const Finger> fingers;
    bool motion{true};
    Time segment{};
    // Optional independent report timestamp, e.g. one report with several
    // timestamped IMU samples. Legacy traces use measurement for both.
    std::optional<Time> report_time;
    // A control overlay can change a button without sampling a new contact.
    bool controls_only{};
    // A device clock can restart without a new input connection.
    std::optional<Time> imu_segment;
    // The effective zero-rate estimate belongs to this sensor session only, in degrees/s.
    std::optional<Triple> gyro_bias;
    Time report()const{return report_time.value_or(measurement);}
    Time sensor_segment()const{return imu_segment.value_or(segment);}
};
}
