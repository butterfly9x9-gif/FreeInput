#pragma once

#include "contracts/hid_semantics.h"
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
        if(!field.variable || field.relative || !field.usage ||
           field.logical_max<=field.logical_min || field.link_collection==UINT16_MAX ||
           field.link_collection>=description.collections.size())continue;
        const char* kind=nullptr;
        switch(field.kind){
        case input::HidFieldKind::Button:kind="button";break;
        case input::HidFieldKind::Axis:kind="axis";break;
        case input::HidFieldKind::Hat:kind="hat";break;
        default:
            if(description.origin!=input::HidInputDescription::Origin::ProtocolLogical ||
               field.usage_page!=0x20 || !((field.usage>=0x453 && field.usage<=0x455) ||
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
        const auto key=std::make_tuple(field.usage_page,field.usage,field.report_id,path);
        const auto occurrence=occurrences[key]++;
        std::ostringstream out;
        out<<"logical_field="<<logical_id<<" kind="<<kind
           <<" page="<<field.usage_page<<" usage="<<field.usage
           <<" report="<<unsigned(field.report_id)<<" occurrence="<<occurrence
           <<" collection="<<path<<" min="<<field.logical_min
           <<" max="<<field.logical_max<<" null="<<field.has_null
           <<" index="<<index<<" channel="<<field.control_index;
        if(field.editor_semantic)out<<" semantic="<<field.editor_semantic;
        rows.push_back(out.str());
    }
    return rows;
}
} // namespace mapper::app
