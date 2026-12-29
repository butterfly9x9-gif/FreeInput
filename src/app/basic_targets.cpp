#include "app/basic_targets.h"
#include <stdexcept>

namespace mapper::app {
std::vector<core::HidOutputValue> required_targets(const core::CompiledPlan& plan) {
    const auto add=[&](const core::BasicBinding& binding,const core::TargetReference& target) {
        if(!target.hid)
            throw std::invalid_argument("official Profile output binding "+std::to_string(binding.id)+
                " requires a profile-addressed HID target; numbered/desktop target found");
    };
    for(const auto& binding:plan.configuration().bindings) {
        if(!binding.enabled)continue;
        if(binding.target.kind==core::TargetKind::Keyboard || binding.target.kind==core::TargetKind::MouseButton ||
           binding.target.kind==core::TargetKind::MouseWheel || binding.target.kind==core::TargetKind::MouseMotion || binding.target.kind==core::TargetKind::Action) {
            if(binding.target.hid)throw std::invalid_argument("desktop binding has a HID target");
        } else add(binding,binding.target);
        if(binding.gyro && binding.gyro->joystick_mapping)
            add(binding,binding.gyro->joystick_y_target);
    }
    const auto demand=core::target_requirement_frame(plan);
    if(!demand.buttons.empty() || !demand.axes.empty() || !demand.hats.empty())
        throw std::invalid_argument("official Profile output requires profile-addressed HID targets");
    return demand.hid_fields;
}
}
