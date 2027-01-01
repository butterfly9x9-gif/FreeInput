#pragma once
#include "core/behavior/digital.h"
#include "core/behavior/motion_types.h"
#include "core/behavior/target.h"
#include "core/touch/types.h"
#include "core/geometry/regions.h"
#include "core/mapping/stick_transform.h"
#include "core/behavior/control_context.h"
#include "core/behavior/condition_source.h"
#include <memory>

namespace mapper::core::behavior {
using stick_transform::Stick;
struct Channel {
    enum class Type {Key,Axis,Trigger,Signal} type{};
    Source source;
    int direction{-1};
    bool negative_half{};
    geometry::Regions regions;
    std::optional<Stick> stick;
    std::optional<TouchInput> touch;
    std::shared_ptr<const Motion> motion;
    filters::Requests stick_scripts;
    std::shared_ptr<const ControlContext> controls;
};
struct ExecutionPlan {
    Plan digital;
    std::vector<Channel> channels;
    std::vector<Route> routes;
    Slot ports{},mouse{};
};
} // namespace mapper::core::behavior
