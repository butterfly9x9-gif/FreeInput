#pragma once
#include <vector>
#include "core/filters/contract.h"
#include "core/behavior/source.h"
#include "core/behavior/response.h"
#include "core/geometry/shaping.h"
#include "core/gyro/filter/engine.h"
#include "core/gyro/posture.h"

namespace mapper::core::behavior {
using geometry::Shape;
using geometry::rad;
struct Gain {
    double low{20},high{200},start{1},finish{1};
    Curve curve;
    double apply(double speed) const;
};
struct Stage {
    bool on{},per_axis{},acceleration{},filter{};
    Shape shape{};
    Triple dead{},end{};
    std::array<Gain,3> gains;
    gyro_filter::Config settings;
    filters::Requests custom;
};
struct Motion {
    enum class Mode {Raw,Pose,Simple,Gravity,Space,Ray} mode{};
    bool needs_gravity()const{
        return mode==Mode::Gravity||mode==Mode::Space||mode==Mode::Ray;
    }
    enum class Gate {Hold,Pause,Toggle} gate{};
    std::vector<Source> members;
    bool any{};
    Triple bias{};
    int horizontal{1},vertical{};
    Vec sign{1,1};
    Stage space,flat;
    struct GestureRule {unsigned index;posture::Config config;};
    std::vector<GestureRule> poses;
};
}
