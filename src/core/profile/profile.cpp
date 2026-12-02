#include "core/core.h"
#include <algorithm>
#include <utility>
#include <stdexcept>
#include <set>

namespace mapper::core {
namespace {
bool equal_key(const SourceKey& a, const SourceKey& b) noexcept { return !(a<b) && !(b<a); }
}
bool SourceReference::matches(const SourceKey& key) const noexcept {
    return (!device || equal_key(*device,key)) &&
        (!instance || *instance==key.instance) &&
        (!identity || equal_key({*identity,0},{key.identity,0}));
}
bool SourceReference::overlaps(const SourceReference& other) const noexcept {
    if (device) return other.matches(*device);
    if (other.device) return matches(*other.device);
    if(instance && other.instance && *instance!=*other.instance)return false;
    return !identity || !other.identity || equal_key({*identity,0},{*other.identity,0});
}
CompiledPlan::CompiledPlan(BasicProfile profile) : configuration_(std::move(profile)) {
    const auto selector = [](const SourceReference& r) {
        if (r.device && !r.matches(*r.device)) throw std::invalid_argument("conflicting logical identity and instance selector");
    };
    for (const auto& b : configuration_.bindings) selector(b.source);
    for (const auto& l : configuration_.layers) selector(l.button);
    BasicMapping::validate(configuration_);
    // Old profiles declared the stick pair on a Simple Gyro binding. Compile
    // that declaration into target-owned policy; Composition never inspects
    // which source produced an axis.
    const auto same_axis=[](const TargetReference& a,const TargetReference& b) {
        return a.kind==TargetKind::Axis && b.kind==TargetKind::Axis &&
            a.hid==b.hid && (a.hid || a.channel==b.channel);
    };
    for(const auto& binding:configuration_.bindings)
        if(binding.enabled && binding.gyro && binding.gyro->joystick_mapping &&
           std::none_of(configuration_.axis_compositions.begin(),configuration_.axis_compositions.end(),
               [&](const auto& pair){return same_axis(pair.x,binding.gyro->joystick_x_target.value_or(binding.target)) &&
                                           same_axis(pair.y,binding.gyro->joystick_y_target);}))
            configuration_.axis_compositions.push_back({binding.gyro->joystick_x_target.value_or(binding.target),binding.gyro->joystick_y_target});
    if(configuration_.axis_compositions.size()>64)
        throw std::invalid_argument("too many target axis compositions");
    for(std::size_t i=0;i<configuration_.axis_compositions.size();++i) {
        const auto& pair=configuration_.axis_compositions[i];
        if(pair.x.kind!=TargetKind::Axis || pair.y.kind!=TargetKind::Axis ||
           pair.x.hid_relative || pair.y.hid_relative || bool(pair.x.hid)!=bool(pair.y.hid) ||
           same_axis(pair.x,pair.y))
            throw std::invalid_argument("target composition needs distinct absolute X/Y axes");
        for(std::size_t j=0;j<i;++j) {
            const auto& prior=configuration_.axis_compositions[j];
            if(same_axis(pair.x,prior.x)||same_axis(pair.x,prior.y)||
               same_axis(pair.y,prior.x)||same_axis(pair.y,prior.y))
                throw std::invalid_argument("overlapping target axis compositions");
        }
    }
    configuration_.compiled_targets.clear();
    configuration_.compiled_axis_compositions.clear();
    for(const auto& binding:configuration_.bindings)if(binding.enabled) {
        configuration_.compiled_targets.push_back(binding.target);
        if(binding.gyro && binding.gyro->joystick_mapping) {
            if(binding.gyro->joystick_x_target)
                configuration_.compiled_targets.push_back(*binding.gyro->joystick_x_target);
            configuration_.compiled_targets.push_back(binding.gyro->joystick_y_target);
        }
    }
    for(const auto& motion:configuration_.quaternion_motions)if(motion.joystick_mapping ||
        (motion.laser_pointer && motion.laser_pointer->target==quaternion_motion::Config::LaserConfig::Target::Joystick)) {
        configuration_.compiled_targets.push_back({TargetKind::Axis,motion.joystick_x,motion.joystick_x_hid});
        configuration_.compiled_targets.push_back({TargetKind::Axis,motion.joystick_y,motion.joystick_y_hid});
    }
    configuration_.compiled_imu.clear();
    std::set<HidOutputSelector> sensor_groups;
    auto register_imu=[&](std::uint64_t id,const quaternion_motion::Config::VirtualImuTargets& imu) {
        if(!configuration_.compiled_imu.emplace(id,imu).second || !sensor_groups.insert(imu.gyro_x).second)
            throw std::invalid_argument("duplicate Virtual IMU stream id or target slot");
        for(const auto& first:{imu.accel_x,imu.gyro_x})for(unsigned axis=0;axis<3;++axis) {
            auto target=first;target.field.usage+=static_cast<std::uint16_t>(axis);
            for(const auto& b:configuration_.bindings)if(b.enabled && b.source.kind==SourceKind::Sensor && b.target.hid==target)
                throw std::invalid_argument("direct sensor binding conflicts with Virtual IMU");
            configuration_.compiled_targets.push_back({TargetKind::Sensor,0,target});
        }
    };
    for(const auto& motion:configuration_.quaternion_motions)if(motion.virtual_imu)register_imu(motion.id,*motion.virtual_imu);
    for(const auto& b:configuration_.bindings)if(b.enabled && b.gyro && b.gyro->virtual_imu) {
        if(std::any_of(configuration_.quaternion_motions.begin(),configuration_.quaternion_motions.end(),
            [&](const auto& stream){return stream.id==b.id;}))throw std::invalid_argument("ambiguous IMU stream id");
        register_imu(b.id,*b.gyro->virtual_imu);
    }
    if(configuration_.raw_imu.size()>64)throw std::invalid_argument("too many raw IMU streams");
    for(const auto& raw:configuration_.raw_imu) {
        if(!raw.id || raw.virtual_imu.aim_match)throw std::invalid_argument("raw IMU requires id and forbids AimMatched");
        for(const auto& q:configuration_.quaternion_motions)if(q.id==raw.id)throw std::invalid_argument("ambiguous raw IMU id");
        for(const auto& b:configuration_.bindings)if(b.id==raw.id)throw std::invalid_argument("ambiguous raw IMU id");
        if(raw.gyro_field.usage_page!=0x20 || raw.gyro_field.usage!=0x457 ||
           raw.accel_field.usage_page!=0x20 || raw.accel_field.usage!=0x453)
            throw std::invalid_argument("raw IMU requires gyro and accel X selectors");
        quaternion_motion::validate_imu_targets(raw.virtual_imu);
        register_imu(raw.id,raw.virtual_imu);
    }
    const auto declared=[&](const TargetReference& axis) {
        return std::any_of(configuration_.compiled_targets.begin(),configuration_.compiled_targets.end(),
            [&](const auto& target){return same_axis(axis,target);});
    };
    for(const auto& pair:configuration_.axis_compositions)if(declared(pair.x)||declared(pair.y)) {
        configuration_.compiled_axis_compositions.push_back(pair);
        configuration_.compiled_targets.push_back(pair.x);
        configuration_.compiled_targets.push_back(pair.y);
    }
    for (std::size_t i=0; i<configuration_.bindings.size(); ++i)
        binding_indices_.emplace(configuration_.bindings[i].id,i);
    timed_ = !configuration_.layers.empty() || std::any_of(configuration_.bindings.begin(),configuration_.bindings.end(),
        [](const auto& b) { return b.condition.mode != TemporalMode::Direct || b.button_behavior.has_value(); });
}
CompiledPlan compile_profile(BasicProfile profile) { return CompiledPlan(std::move(profile)); }
UnifiedOutputFrame target_requirement_frame(const CompiledPlan& plan) {
    UnifiedOutputFrame out;out.valid=true;
    std::set<std::pair<HidOutputSelector,HidOutputKind>> hid;
    std::set<std::pair<EventKind,std::uint16_t>> events;
    std::set<std::size_t> numbered_axes;
    const auto add=[&](const TargetReference& target) {
        if(target.hid) {
            const auto kind=target.kind==TargetKind::Button?HidOutputKind::Button:
                target.kind==TargetKind::Hat?HidOutputKind::Hat:
                target.kind==TargetKind::Sensor?HidOutputKind::Sensor:
                target.hid_relative?HidOutputKind::RelativeAxis:HidOutputKind::Axis;
            hid.emplace(*target.hid,kind);return;
        }
        switch(target.kind) {
        case TargetKind::Button:out.buttons.resize(std::max(out.buttons.size(),target.channel+1));break;
        case TargetKind::Axis:out.axes.resize(std::max(out.axes.size(),target.channel+1));numbered_axes.insert(target.channel);break;
        case TargetKind::Hat:out.hats.resize(std::max(out.hats.size(),target.channel+1));break;
        case TargetKind::Keyboard:events.emplace(EventKind::Keyboard,static_cast<std::uint16_t>(target.channel));break;
        case TargetKind::MouseButton:events.emplace(EventKind::MouseButton,static_cast<std::uint16_t>(target.channel));break;
        case TargetKind::MouseWheel:events.emplace(EventKind::MouseWheel,0);break;
        case TargetKind::MouseMotion:events.emplace(EventKind::MouseMotion,0);break;
        case TargetKind::Action:events.emplace(EventKind::Action,static_cast<std::uint16_t>(target.channel));break;
        case TargetKind::Sensor:throw std::invalid_argument("sensor target requires HID identity");
        }
    };
    for(const auto& b:plan.configuration().bindings)if(b.enabled) {
        add(b.target);
        if(b.gyro && b.gyro->joystick_mapping) {
            if(b.gyro->joystick_x_target)add(*b.gyro->joystick_x_target);
            add(b.gyro->joystick_y_target);
        }
    }
    for(const auto& config:plan.configuration().quaternion_motions) {
        if(config.joystick_mapping || (config.laser_pointer &&
            config.laser_pointer->target==quaternion_motion::Config::LaserConfig::Target::Joystick)) {
            add({TargetKind::Axis,config.joystick_x,config.joystick_x_hid});
            add({TargetKind::Axis,config.joystick_y,config.joystick_y_hid});
        }
        if(config.mouse_mapping)events.emplace(EventKind::MouseMotion,0);
    }
    for(const auto& target:plan.configuration().compiled_targets)if(target.kind==TargetKind::Sensor)add(target);
    // A policy with no active producer does not require a route. If either
    // axis is active, both axes belong to the target's neutral state.
    for(const auto& pair:plan.configuration().axis_compositions) {
        const auto demanded=[&](const TargetReference& axis) {
            if(axis.hid)return std::any_of(hid.begin(),hid.end(),[&](const auto& value){return value.first==*axis.hid;});
            return numbered_axes.contains(axis.channel);
        };
        if(demanded(pair.x)||demanded(pair.y)){add(pair.x);add(pair.y);}
    }
    for(const auto& [target,kind]:hid)out.hid_fields.push_back({target,kind,0});
    for(const auto& [kind,code]:events)out.events.push_back({kind,code,false,0,0});
    return out;
}
void CompiledPlan::swap(CompiledPlan& other) noexcept {
    configuration_.bindings.swap(other.configuration_.bindings);
    configuration_.layers.swap(other.configuration_.layers);
    configuration_.quaternion_motions.swap(other.configuration_.quaternion_motions);
    configuration_.axis_compositions.swap(other.configuration_.axis_compositions);
    configuration_.compiled_targets.swap(other.configuration_.compiled_targets);
    configuration_.compiled_axis_compositions.swap(other.configuration_.compiled_axis_compositions);
    std::swap(configuration_.numbered_passthrough,other.configuration_.numbered_passthrough);
    binding_indices_.swap(other.binding_indices_); std::swap(timed_,other.timed_);
}
std::optional<std::size_t> CompiledPlan::binding_index(BindingId id) const noexcept {
    const auto found = binding_indices_.find(id);
    if (found == binding_indices_.end()) return {};
    return found->second;
}
} // namespace mapper::core
