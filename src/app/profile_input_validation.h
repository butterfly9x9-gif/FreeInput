#pragma once
#include "core/state/input_state.h"
#include "contracts/hid_normalization.h"

namespace mapper::app {
// Shared preflight/live descriptor check. No protocol, vendor, wire-layout or
// observed-value assumptions. A null descriptor means not learned yet.
inline const char* profile_input_error(const core::BasicProfile& profile,
    const core::SourceKey& key,std::shared_ptr<const input::HidInputDescription> description) {
    if(!description)return nullptr;
    core::SourceState state;state.current.hid_description=description;
    const auto reference=[&](const core::SourceReference& source,bool relative=false) {
        if(!source.matches(key) || !source.hid)return true;
        const auto index=state.field_index(*source.hid);
        return index && description->fields[*index].relative==relative;
    };
    if(profile.gyro_clutch && !reference(profile.gyro_clutch->source))return "gyro_clutch_input";
    for(const auto& layer:profile.layers)if(!reference(layer.button))return "layer_input";
    for(const auto& binding:profile.bindings) {
        if(!binding.enabled)continue;
        if(!reference(binding.source,binding.hid_relative_motion.has_value()))return "binding_input_or_relative_mode";
        if(binding.stick_processing && !reference(binding.stick_processing->other_axis))return "stick_other_axis";
        if(binding.button_behavior)for(const auto& member:binding.button_behavior->chord)
            if(!reference(member))return "chord_member";
        if(!binding.source.matches(key) || (binding.source.kind!=core::SourceKind::TouchRegion &&
            binding.source.kind!=core::SourceKind::TouchClickRegion))continue;
        // All required fields must belong to one contact. Root single-contact
        // pads/screens and child Finger collections use the same normalization.
        bool supported=false;
        for(const auto& tip:description->fields) {
            if(tip.usage_page!=0x0d || tip.usage!=0x42 || tip.relative)continue;
            const auto contact=hid_finger_collection(*description,tip.link_collection);
            if(contact==UINT16_MAX)continue;
            const auto axis=[&](unsigned usage){return std::any_of(description->fields.begin(),description->fields.end(),[&](const auto& f){
                return f.usage_page==1 && f.usage==usage && !f.relative && f.logical_max>f.logical_min &&
                    hid_finger_collection(*description,f.link_collection)==contact;
            });};
            const bool need_x=binding.source.touch_zone!=core::TouchZone::Any || binding.touch_action.has_value();
            if((!need_x || axis(0x30)) && (!binding.touch_action || axis(0x31))){supported=true;break;}
        }
        if(!supported)return "touch_region_not_declared";
    }
    return nullptr;
}
}
