#pragma once
#include "config/json_view.h"

namespace mapper::config::orbit {
// Legacy editors wrote a sensor offset into the action. Only touch the
// named motion record, never a Lua parameter or another control's "bias".
inline bool strip_device_bias(json::Value::Object& data){
    auto motion=data.find("motion");
    if(motion==data.end())return false;
    auto p=std::get_if<json::Value::Object>(&motion->second.data);
    return p&&p->erase("bias")!=0;
}
inline bool strip_binding_bias(json::Value::Object& data){
    bool changed=strip_device_bias(data);
    auto it=data.find("operationTemplate");
    if(it!=data.end())if(auto def=std::get_if<json::Value::Object>(&it->second.data)){
        auto common=def->find("common");
        if(common!=def->end())if(auto p=std::get_if<json::Value::Object>(&common->second.data))
            changed|=strip_device_bias(*p);
    }
    return changed;
}
// Only these direct children of a motion editor are presentation data.
// Nested parameters (especially user scripts) can use the same names.
inline const std::vector<std::string> motion_view_fields{"camera","expanded","panelOpen","viewport","selected","focus"};
inline void omit_editor_view(json::Value::Object& settings){
    auto clear=[](json::Value::Object& data){
        auto it=data.find("motion");
        if(it!=data.end())
            if(auto motion=std::get_if<json::Value::Object>(&it->second.data))
                for(const auto& key:motion_view_fields)motion->erase(key);
    };
    clear(settings);
    auto op=settings.find("operationTemplate");
    if(op==settings.end())return;
    if(auto def=std::get_if<json::Value::Object>(&op->second.data)){
        auto it=def->find("common");
        if(it!=def->end())if(auto common=std::get_if<json::Value::Object>(&it->second.data))clear(*common);
    }
}

inline bool same_settings(json::View a,json::View b){
    if(!a.get<json::Value::Object>()||!b.get<json::Value::Object>())
        return (!a.p&&!b.p)||(a.p&&b.p&&json::write(*a.p)==json::write(*b.p));
    auto left=a.object(),right=b.object();
    strip_binding_bias(left);strip_binding_bias(right);
    omit_editor_view(left);
    omit_editor_view(right);
    return json::write(json::Value{std::move(left)})==json::write(json::Value{std::move(right)});
}
}
