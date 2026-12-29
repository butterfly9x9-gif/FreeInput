#pragma once
#include "app/windows_sources.h"
#include "platform/windows/hidhide/hidhide_host.h"
#include <algorithm>
#include <windows.h>

namespace windows_host::hidhide {
// Use the same identity checks for a read-only preview and the locked start.
// Never authorize an instance solely from a label, model, or input slot.
struct Selection {
    std::vector<PhysicalInputIdentity> interfaces;
    std::vector<std::wstring> instances;
    bool all_listed{};
    bool permits(const HidHideStatus& status,const std::vector<std::wstring>& approved)const {
        return status.cloak_enabled || std::ranges::all_of(status.hidden_device_instances,[&](const auto& id){
            return std::ranges::any_of(approved,[&](const auto& path){return !_wcsicmp(id.c_str(),path.c_str());});
        });
    }
};
inline std::optional<Selection> resolve_selection(const HidHideHost& host,const HidHideStatus& status,
        const std::vector<mapper::app::InputEndpoint>& endpoints){
    if(endpoints.empty()||status.inverse_app_list_enabled)return {};
    Selection result;
    for(auto& endpoint:endpoints){
        auto raw=mapper::app::hidhide_interface(endpoint);
        if(raw.empty()||raw.size()>32767||raw.find('\0')!=raw.npos)return {};
        auto n=static_cast<int>(raw.size());
        std::wstring path(n,L'\0');
        auto used=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,raw.data(),n,path.data(),n);
        if(!used)return {};
        path.resize(used);
        result.interfaces.push_back({path});
        if(!endpoint.dedicated_xusb_interface.empty())
            result.interfaces.push_back({path,endpoint.dedicated_xusb_interface});
    }
    result.all_listed=true;
    for(auto& identity:result.interfaces){
        const auto match=host.match_selected_device(identity,status);
        if(match.status!=MatchStatus::Matched||match.device_instance_path.empty())return {};
        identity.expected_instance=match.device_instance_path;
        result.instances.push_back(match.device_instance_path);
        result.all_listed&=std::ranges::any_of(status.hidden_device_instances,[&](const auto& path){
            return !_wcsicmp(path.c_str(),match.device_instance_path.c_str());
        });
    }
    return result;
}
}
