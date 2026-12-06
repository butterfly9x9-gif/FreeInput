#pragma once

#include "contracts/hid_semantics.h"
#include "contracts/hid_value_identity.h"
#include <algorithm>
#include <map>
#include <sstream>
#include <string>
#include <tuple>
#include <vector>

namespace mapper::app {

// Read-only listing of descriptor or translated logical input items. No model-specific
// meaning is inferred from a Usage; fields that cannot form an exact Profile
// selector are deliberately not offered to the ordinary mapping editor.
inline std::vector<std::string> input_field_rows(
    const std::string& logical_id, const input::HidInputDescription& description) {
    std::vector<std::string> rows;
    std::map<std::tuple<unsigned,unsigned,unsigned,std::string>,unsigned> occurrences;
    for(std::size_t index=0;index<description.fields.size();++index){
        const auto& field=description.fields[index];
        if((!field.variable && field.array_slot!=0) || field.relative || (field.variable && !field.usage) ||
           field.logical_max<=field.logical_min || field.link_collection==UINT16_MAX ||
           field.link_collection>=description.collections.size())continue;
        const char* kind=nullptr;
        switch(field.kind){
        case input::HidFieldKind::Button:kind="button";break;
        case input::HidFieldKind::Axis:kind="axis";break;
        case input::HidFieldKind::Hat:kind="hat";break;
        default:
            if(field.usage_page==7 || field.usage_page==9){kind="button";break;}
            if(field.usage_page!=0x20 || !((field.usage>=0x453 && field.usage<=0x455) ||
                                            (field.usage>=0x457 && field.usage<=0x459)))continue;
            kind="sensor";break;
        }
        std::vector<std::string> parts;
        auto node=field.link_collection;
        while(node!=UINT16_MAX && node<description.collections.size() && parts.size()<64){
            const auto& collection=description.collections[node];
            parts.push_back(std::to_string(collection.usage_page)+":"+
                std::to_string(collection.usage)+":"+std::to_string(collection.instance));
            node=collection.parent;
        }
        if(node!=UINT16_MAX || parts.empty())continue;
        std::reverse(parts.begin(),parts.end());
        std::string path;
        for(const auto& part:parts)path+=(path.empty()?"":"/")+part;
        std::vector<std::uint32_t> usages;
        if(field.variable)usages.push_back((std::uint32_t(field.usage_page)<<16)|field.usage);
        else if(!field.array_usages.empty())usages=field.array_usages;
        else for(unsigned usage=field.usage_min;usage<=field.usage_max;++usage)
            usages.push_back((std::uint32_t(field.usage_page)<<16)|usage);
        std::sort(usages.begin(),usages.end());
        usages.erase(std::unique(usages.begin(),usages.end()),usages.end());
        for(auto qualified:usages) {
            const auto page=qualified>>16,usage=qualified&65535;
            if(!usage || (!field.variable && page!=7 && page!=9))continue;
            const auto key=std::make_tuple(page,usage,field.report_id,path);
            auto occurrence=occurrences[key];
            occurrences[key]+=field.variable?1:field.report_count;
            // Repeated sensor values are samples of one selector, not several
            // independently selectable sensors. Keep independent collections
            // and repeated streams distinct, as normalize_hid_sensors does.
            if(std::string_view(kind)=="sensor") {
                if(field.value_array && field.array_slot)continue;
                occurrence= input::hid_value_occurrence(description,index);
            }
            std::ostringstream out;
            out<<"logical_field="<<logical_id<<" kind="<<kind
               <<" page="<<page<<" usage="<<usage
               <<" report="<<unsigned(field.report_id)<<" occurrence="<<occurrence
               <<" collection="<<path<<" min="<<(field.variable?field.logical_min:0)
               <<" max="<<(field.variable?field.logical_max:1)<<" null="<<field.has_null
               <<" index="<<index<<" channel="<<(field.variable?field.control_index:usage-1);
            if(!field.variable)out<<" array=1";
            rows.push_back(out.str());
        }
    }
    return rows;
}
} // namespace mapper::app
