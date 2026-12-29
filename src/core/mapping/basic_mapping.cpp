#include "core/mapping/camera_actions.h"
#include <algorithm>
#include "core/raw_imu.h"
#include "core/gyro/simple_pipeline.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <numbers>
#include <set>
#include <stdexcept>
#include <tuple>
#include <type_traits>
#include <utility>

namespace mapper::core {
namespace {
bool event_target(TargetKind k) noexcept {
    return k == TargetKind::Keyboard || k == TargetKind::MouseButton || k == TargetKind::Action || k == TargetKind::MouseWheel;
}
}
void BasicMapping::validate(const BasicProfile& profile) {
    TemporalState::validate(profile);
    CameraActions::validate(profile);
    if(profile.gyro_clutch) {
        const auto& c=*profile.gyro_clutch;gyro_clutch::validate(c.settings);
        if(c.source.kind!=SourceKind::Button&&c.source.kind!=SourceKind::Axis)
            throw std::invalid_argument("gyro clutch requires button or absolute axis");
    }
    GyroPipeline::validate(profile);
    std::set<std::uint64_t> quaternion_ids;
    std::set<HidOutputSelector> virtual_sensor_targets;
    for(const auto& config:profile.quaternion_motions) {
        quaternion_motion::Pipeline::validate(config);
        if(config.virtual_imu)for(const auto& first:{config.virtual_imu->accel_x,config.virtual_imu->gyro_x})
            for(unsigned axis=0;axis<3;++axis) {
                auto target=first;target.field.usage=static_cast<std::uint16_t>(first.field.usage+axis);
                if(!virtual_sensor_targets.insert(target).second)
                    throw std::invalid_argument("multiple Quaternion streams target one Virtual IMU field");
                for(const auto& binding:profile.bindings)if(binding.enabled &&
                    binding.target.kind==TargetKind::Sensor && binding.target.hid && *binding.target.hid==target)
                    throw std::invalid_argument("Virtual IMU target conflicts with direct sensor binding");
            }
        if(!quaternion_ids.insert(config.id).second)throw std::invalid_argument("duplicate Quaternion Motion id");
    }
    BasicMotion::validate(profile);
    std::set<BindingId> ids;
    std::map<HidOutputSelector,std::pair<TargetKind,bool>> hid_target_kinds;
    std::vector<std::pair<TargetReference,TargetReference>> joystick_pairs;
    const auto same_stick_axis=[](const TargetReference& a,const TargetReference& b) {
        return a.kind==TargetKind::Axis && b.kind==TargetKind::Axis &&
            a.hid==b.hid && (a.hid.has_value() || a.channel==b.channel);
    };
    for (const auto& b : profile.bindings) {
        if(b.enabled && b.gyro && b.gyro->joystick_mapping) {
            const auto& y=b.gyro->joystick_y_target;
            const auto& x=b.gyro->joystick_x_target.value_or(b.target);
            if(x.kind!=TargetKind::Axis || y.kind!=TargetKind::Axis ||
               x.hid_relative || y.hid_relative || bool(x.hid)!=bool(y.hid) ||
               same_stick_axis(x,y))
                throw std::invalid_argument("gyro joystick requires distinct compatible absolute X/Y axes");
            for(const auto& pair:joystick_pairs)if(
                (same_stick_axis(pair.first,x)||same_stick_axis(pair.second,x)||
                 same_stick_axis(pair.first,y)||same_stick_axis(pair.second,y)) &&
                !(same_stick_axis(pair.first,x)&&same_stick_axis(pair.second,y)))
                throw std::invalid_argument("overlapping joystick composition pairs");
            joystick_pairs.emplace_back(x,y);
        }
        if(b.touch_action) {
            const auto& t=*b.touch_action;t.region.validate();t.motion.validate();
            if(!std::isfinite(t.gain)||t.gain<=0||t.gain>10000000||
               (b.source.kind!=SourceKind::TouchRegion && b.source.kind!=SourceKind::TouchClickRegion) ||
               b.condition.mode!=TemporalMode::Direct || b.condition.layer || !b.condition.chord_buttons.empty() ||
               b.processing || b.button_behavior || b.axis_digital || b.axis_motion || b.hid_relative_motion ||
               b.stick_processing || b.trigger_processing || b.flick || b.gyro)
                throw std::invalid_argument("invalid touch action");
            const auto mode=t.mode;
            if((mode==TouchActionConfig::Mode::Click)!=(b.source.kind==SourceKind::TouchClickRegion))
                throw std::invalid_argument("touch click requires a physical click selector; other actions require a touch region");
            const bool mouse=mode==TouchActionConfig::Mode::MouseX||mode==TouchActionConfig::Mode::MouseY||mode==TouchActionConfig::Mode::Flick;
            const bool axis=mode==TouchActionConfig::Mode::StickX||mode==TouchActionConfig::Mode::StickY;
            if(mouse?b.target.kind!=TargetKind::MouseMotion:axis?b.target.kind!=TargetKind::Axis:
               !(b.target.kind==TargetKind::Button||b.target.kind==TargetKind::Keyboard||b.target.kind==TargetKind::MouseButton||b.target.hat_mask))
                throw std::invalid_argument("touch action target mismatch");
        }
        if (b.source.channel == std::numeric_limits<std::size_t>::max())
            throw std::invalid_argument("invalid source channel");
        if (b.source.hid && (b.source.hid->usage_page == 0 || b.source.hid->usage == 0 ||
            b.source.hid->collection_path.empty() || b.source.hid->collection_path.size() > 64))
            throw std::invalid_argument("invalid HID field selector");
        if(b.source.kind==SourceKind::TouchClickRegion &&
           (!b.source.hid || (b.source.touch_zone==TouchZone::Any && !b.touch_action)))
            throw std::invalid_argument("regional touch click requires an exact physical click HID field and zone");
        if (!b.id || !ids.insert(b.id).second || b.target.channel == std::numeric_limits<std::size_t>::max())
            throw std::invalid_argument("invalid/duplicate binding identity or target");
        if (b.target.hid) {
            const auto& f = b.target.hid->field;
            if (!f.usage_page || !f.usage || f.collection_path.empty() || f.collection_path.size() > 64 ||
                (b.target.kind != TargetKind::Button && b.target.kind != TargetKind::Axis &&
                 b.target.kind != TargetKind::Hat && b.target.kind != TargetKind::Sensor))
                throw std::invalid_argument("invalid virtual HID target selector");
            const auto [it, inserted] = hid_target_kinds.emplace(*b.target.hid,
                std::make_pair(b.target.kind,b.target.hid_relative));
            if (!inserted && it->second != std::make_pair(b.target.kind,b.target.hid_relative))
                throw std::invalid_argument("conflicting virtual HID target kinds");
            if (b.target.hid_relative && b.target.kind != TargetKind::Axis)
                throw std::invalid_argument("relative virtual HID target must be an axis");
            if (b.target.hid_relative && (!b.hid_relative_motion || b.source.kind != SourceKind::Axis ||
                !b.source.hid || b.target.hid->field.usage_page != 1 ||
                b.target.hid->field.usage != (b.hid_relative_motion->vertical ? 0x31 : 0x30)))
                throw std::invalid_argument("relative virtual HID target requires matching relative source and X/Y motion config");
        }
        if (event_target(b.target.kind) && b.target.channel > std::numeric_limits<std::uint16_t>::max())
            throw std::invalid_argument("event target code exceeds contract");
        if (b.target.hat_mask && (b.target.kind != TargetKind::Hat || (b.target.hat_mask != 1 && b.target.hat_mask != 2 && b.target.hat_mask != 4 && b.target.hat_mask != 8)))
            throw std::invalid_argument("target hat_mask must select one cardinal direction");
        if(b.target.kind==TargetKind::MouseWheel && (static_cast<std::int16_t>(b.target.channel)==0 || std::abs(static_cast<int>(static_cast<std::int16_t>(b.target.channel)))>100))
            throw std::invalid_argument("mouse wheel steps must be nonzero and within -100..100");
        const bool digital = b.target.kind == TargetKind::Button || event_target(b.target.kind) || b.target.hat_mask || b.camera_action.has_value();
        if (!((b.touch_action.has_value()) || (b.source.kind == SourceKind::Button && digital) ||
              (b.source.kind == SourceKind::Button && b.target.hid && b.target.kind == TargetKind::Axis) ||
              (b.source.kind == SourceKind::Axis && b.target.kind == TargetKind::Axis) ||
              (b.source.kind == SourceKind::Axis && digital && b.axis_digital) ||
              (b.source.kind == SourceKind::Axis && b.target.kind == TargetKind::MouseMotion && (b.axis_motion || b.flick)) ||
              (b.source.kind == SourceKind::Axis && b.hid_relative_motion &&
                  (b.target.kind == TargetKind::MouseMotion || b.target.hid_relative)) ||
              (b.source.kind == SourceKind::Hat && (digital || b.target.kind == TargetKind::Hat)) ||
              (b.source.kind == SourceKind::Sensor && b.source.hid && b.target.hid &&
               b.target.kind == TargetKind::Sensor && b.condition.mode == TemporalMode::Direct && !b.processing) ||
              ((b.source.kind == SourceKind::TouchRegion || b.source.kind == SourceKind::TouchClickRegion) && digital &&
                  b.condition.mode == TemporalMode::Direct && !b.condition.layer &&
                  b.condition.chord_buttons.empty() && !b.processing) ||
              (b.source.kind == SourceKind::Gyro &&
                  ((b.gyro && b.gyro->posture) || b.target.kind == TargetKind::MouseMotion || b.target.kind == TargetKind::Axis || (b.gyro && b.gyro->virtual_imu && b.target.kind==TargetKind::Sensor)))))
            throw std::invalid_argument("unsupported source/target mapping");
        if (b.source.kind == SourceKind::Hat && digital && (!b.source.hat_mask || b.source.hat_mask > 15))
            throw std::invalid_argument("invalid hat direction mask");
        if (b.processing && (b.source.kind != SourceKind::Axis ||
            (b.target.kind != TargetKind::Axis && !b.axis_digital && !b.axis_motion)))
            throw std::invalid_argument("numeric Processing requires supported Axis binding");
    }
}
std::vector<MappingContribution> BasicMapping::evaluate(const BasicProfile& profile, const InputState& state, const TemporalState* temporal) {
    if (!temporal && (!profile.layers.empty() || std::any_of(profile.bindings.begin(),profile.bindings.end(),
        [](const auto& b) { return b.condition.layer || !b.condition.chord_buttons.empty() || b.condition.mode != TemporalMode::Direct ||
            b.button_behavior || (b.axis_digital&&b.axis_digital->release_threshold); })))
        throw std::logic_error("conditional mapping requires TemporalState");
    std::vector<MappingContribution> out;
    for (const auto& [key, source] : state.sources()) {
        for (const auto& b : profile.bindings) {
            if (b.source.kind == SourceKind::Gyro || b.axis_motion || b.hid_relative_motion || b.flick) continue;
            if (!b.enabled || !b.source.matches(key)) continue;
            if (temporal && !temporal->allows(b,key,source)) continue;
            ChannelState selected;
            if(b.touch_action){
                if(b.target.kind==TargetKind::MouseMotion)continue;
                const auto found=source.touch_actions.find(b.id);
                selected.valid=true;selected.value=found==source.touch_actions.end()?0:found->second.value;
            }else if(b.source.kind==SourceKind::TouchRegion){
                if(!source.current.capabilities.touch_contacts)continue;
                selected.valid=true;
                for(const auto& contact:source.current.touch){
                    if(!contact.active)continue;
                    const auto zone=b.source.touch_zone;
                    if(zone==TouchZone::Any){selected.value=1;break;}
                    if(!std::isfinite(contact.x) || contact.x<0 || contact.x>1)continue;
                    const auto x=double(contact.x);
                    if((zone==TouchZone::Left && x<1.0/3.0) ||
                       (zone==TouchZone::Middle && x>=1.0/3.0 && x<2.0/3.0) ||
                       (zone==TouchZone::Right && x>=2.0/3.0)){
                        selected.value=1;break;
                    }
                }
            }else if(b.source.kind==SourceKind::TouchClickRegion){
                selected.valid=true;
                const auto held=source.touch_click_held.find(b.id);
                const auto zone=source.touch_click_zone.find(b.id);
                selected.value=held!=source.touch_click_held.end() && held->second &&
                    zone!=source.touch_click_zone.end() && zone->second && *zone->second==b.source.touch_zone;
            }else selected=source.channel(b.source);
            if (!selected.valid) continue; // unavailable is not a valid false/zero channel
            auto v = selected.value;
            if (b.condition.mode == TemporalMode::Tap || b.button_behavior) v = 1;
            if(b.axis_digital) {
                const auto& d=*b.axis_digital;
                const auto normalized=basic_axis_value(b,source);if(!normalized)continue;
                v=b.axis_range ? 1 : d.release_threshold ? 1 : *normalized*d.direction>=d.threshold ? 1 : 0;
            } else if(b.stick_processing||b.trigger_processing||b.axis_range||b.scalar_control||b.output_curve) {
                const auto normalized=basic_axis_value(b,source);if(!normalized)continue;
                v=static_cast<std::int32_t>(std::lround(*normalized*(*normalized<0?32768:32767)));
            } else if (b.processing) v = b.processing->apply_axis(static_cast<std::int16_t>(v));
            if (!b.button_behavior && b.condition.mode != TemporalMode::Tap && b.source.kind == SourceKind::Hat && (b.target.kind != TargetKind::Hat || b.target.hat_mask)) v = (v & b.source.hat_mask) != 0 ? 1 : 0;
            if (b.source.kind == SourceKind::Button && b.target.hid && b.target.kind == TargetKind::Axis)
                v = v ? 32767 : 0;
            if (b.target.hat_mask) v = v ? b.target.hat_mask : 0;
            out.push_back({key, b.id, b.target, v, b.priority});
        }
        if (!profile.numbered_passthrough) continue;
        const auto add = [&](SourceKind sk, TargetKind tk, std::size_t count) {
            for (std::size_t i = 0; i < count; ++i)
                out.push_back({key, 0, {tk, i}, source.channel(sk, i).value, std::numeric_limits<int>::min()});
        };
        add(SourceKind::Button, TargetKind::Button, source.current.buttons.size());
        add(SourceKind::Axis, TargetKind::Axis, source.current.axes.size());
        add(SourceKind::Hat, TargetKind::Hat, source.current.hats.size());
    }
    return out;
}
}
