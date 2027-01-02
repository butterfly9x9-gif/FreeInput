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
// Only direct children of a known editor record are display state.
// Script parameters with the same spelling remain part of the signal.
inline const std::map<std::string,std::vector<std::string>> editor_fields{
    {"motion",{"camera","expanded","panelOpen","viewport","selected","focus"}},
    {"analogOutput",{"editAxis"}}
};
inline bool omit_editor_view(json::Value::Object& settings){
    bool removed=false;
    auto clear=[&](json::Value::Object& data){
        for(const auto& [section,keys]:editor_fields){
            auto it=data.find(section);
            if(it==data.end())continue;
            if(auto view=std::get_if<json::Value::Object>(&it->second.data))
                for(const auto& key:keys)removed|=view->erase(key)!=0;
        }
    };
    clear(settings);
    auto op=settings.find("operationTemplate");
    if(op==settings.end())return removed;
    if(auto def=std::get_if<json::Value::Object>(&op->second.data)){
        auto it=def->find("common");
        if(it!=def->end())if(auto common=std::get_if<json::Value::Object>(&it->second.data))clear(*common);
    }
    return removed;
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
