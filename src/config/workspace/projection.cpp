#include "config/workspace/projection.h"

namespace mapper::config::workspace {
void describe_editor(Object& response){
    Object view;
    for(const auto& [section,keys]:orbit::editor_fields)view[section]=strings(keys);
    response["motionView"]=view.at("motion"); // Existing SDK clients.
    response["editorView"]=Value{std::move(view)};
}
bool editor_change(View path){
    if(path.at(0).str()!="profiles")return false;
    size_t i=2;
    auto take=[&](const char* field){
        if(path.at(i).str()!=field)return false;
        ++i;
        return true;
    };
    if(take("operationInstances")){
        ++i;
        if(!take("common"))return false;
    }else{
        if(take("behaviorLayers")){
            ++i;
            if(!take("rows"))return false;
            ++i;
        }else if(take("bindings"))++i;
        if(take("params"))++i;
        else if(!take("auto")||!take("settings"))return false;
        if(take("operationTemplate")&&!take("common"))return false;
    }
    const auto section=orbit::editor_fields.find(path.at(i).str());
    return section!=orbit::editor_fields.end()&&has(section->second,path.at(i+1).str());
}
namespace {
constexpr auto tag="editOperation";
void expand(Value& data,View definitions){
    View r(data);
    if(!r["instanceId"].p)return;
    auto ref=required(r["instanceId"]);
    auto def=r["operationTemplate"].p?r["operationTemplate"]:definitions[ref];
    if(!def.p)return;
    auto kind=required(def["kind"]);
    auto slots=list(r["slotIds"]);
    auto common=fields(def["common"]);
    Strings shared;
    for(const auto& [key,_]:common)shared.push_back(key);
    Array ranges;
    for(auto& id:slots){
        auto local=def["slots"][id];
        check(local.get<Object>(),"missing operation slot");
        if(kind=="pose")object(object(common["motion"])["gestures"])[id]=*local.p;
        else if(kind=="regions")ranges.push_back(*local.p);
        else{
            // A multi-slot editor for these kinds is not part of the old view.
            // Retain an external client's richer reference without flattening it.
            if(slots.size()!=1)return;
            for(auto& [key,value]:local.object())common[key]=value;
        }
    }
    if(kind=="regions")common["stickRanges"]=Value{std::move(ranges)};
    if(r["bindingId"].p)common["bindingId"]=*r["bindingId"].p;
    common[tag]=Value{Object{{"id",Value{ref}},{"kind",Value{kind}},{"slots",strings(slots)},{"shared",strings(shared)}}};
    data=Value{std::move(common)};
}

struct Definition {
    string ref;
    Object fields;
    Object slots;
    Strings order;
};
Definition split(Value& data,const string& port,const string& action){
    auto meta=View(data)[tag];
    Definition result;
    auto& ref=result.ref;
    ref=required(meta["id"]);
    auto kind=required(meta["kind"]);
    auto& p=object(data);
    Object binding;
    if(p.contains("bindingId"))binding["bindingId"]=p.at("bindingId");
    p.erase("bindingId");
    auto slot=[&](string id,Value value){
        if(id.empty())id=action+"/"+std::to_string(result.order.size());
        check(result.slots.emplace(id,std::move(value)).second,"duplicate editor slot");
        result.order.push_back(id);
    };
    Object common;
    // Preserve extension fields owned by the operation, including ones
    // unknown to the desktop editor. Slot fields are kept separately.
    for(View name:meta["shared"].list()){
        auto key=required(name);
        if(key!=tag&&p.contains(key))common.emplace(key,p.at(key));
    }
    if(kind=="pose"){
        for(auto& [k,v]:View(data)["motion"]["gestures"].object())slot(k,v);
        object(p.at("motion")).erase("gestures");
        common["motion"]=p.at("motion");
    }else if(kind=="regions"){
        for(View r:View(data)["stickRanges"].list())
            slot(r["id"].str(meta["slots"].at(result.order.size()).str()),*r.p);
        if(p.contains("stickShape"))common.emplace("stickShape",p.at("stickShape"));
    }else{
        check(kind=="gestures"||kind=="ranges","unknown editor operation");
        auto id=meta["slots"].at(0).str();
        p.erase(tag);
        if(kind=="gestures"&&p.contains("exclusive")){
            common.emplace("exclusive",p.at("exclusive"));
            p.erase("exclusive");
        }
        for(auto& [key,_]:common)p.erase(key);
        slot(id,Value{p});
    }
    check(!result.order.empty(),"empty operation");
    result.fields={{"kind",Value{kind}},{"endpoint",Value{port}},{"common",Value{std::move(common)}}};
    binding["instanceId"]=Value{ref};
    binding["slotIds"]=strings(result.order);
    data=Value{std::move(binding)};
    return result;
}

void history(Value& doc,bool unpack){
    auto actions=View(doc)["actionIds"];
    for(auto& [idx,h]:object(object(doc).at("history"))){
        auto visit=[&](const string& port,Value& v){
            if(unpack){expand(v,{});return;}
            if(!View(v)[tag].p)return;
            auto d=split(v,port,required(actions.at(std::stoul(idx))));
            d.fields["slots"]=Value{std::move(d.slots)};
            object(v)["operationTemplate"]=Value{std::move(d.fields)};
        };
        auto& row=object(h);
        if(row.contains("settings"))for(auto& [key,v]:object(row.at("settings"))){
            auto prefix=idx+"|in|";
            if(key.starts_with(prefix))visit(key.substr(prefix.size()),v);
        }
        if(row.contains("variants"))for(auto& [key,v]:object(row.at("variants")))
            if(key.starts_with("in|"))for(auto& option:std::get<Array>(v.data))visit(key.substr(3),option);
    }
}
// Edited layer slots carry the same portable template as recorded choices.
// They never mutate the base definition when the editor is collected.
void layer_choices(Value& profile,bool unpack){
    auto& obj=object(profile);
    if(!obj.contains("behaviorLayers"))return;
    auto& layers=std::get<Array>(obj.at("behaviorLayers").data);
    check(layers.size()<=16,"too many layers");
    for(auto& layer:layers)for(auto& [action,patch]:object(object(layer).at("rows"))){
        auto& row=object(patch);
        if(!row.contains("params"))continue;
        for(auto& [key,entry]:object(row.at("params"))){
            if(!key.starts_with("in|"))continue;
            if(unpack){expand(entry,{});continue;}
            if(!View(entry)[tag].p)continue;
            collect_input(entry,key.substr(3),action);
        }
    }
}
template<class F> void inputs(Value& profile,F visit){
    auto& p=object(profile);
    if(!p.contains("params"))return;
    auto& params=object(p.at("params"));
    for(auto& [idx,row]:View(profile)["bindings"].object())for(View input:View(row)["in"].list()){
        auto port=input.str();
        auto it=params.find(idx+"|in|"+port);
        if(it!=params.end())visit(idx,port,it->second);
    }
}
}
void collect_input(Value& entry,const string& port,const string& action){
    if(!View(entry)[tag].p)return;
    auto d=split(entry,port,action);
    d.fields["slots"]=Value{std::move(d.slots)};
    object(entry)["operationTemplate"]=Value{std::move(d.fields)};
}
void project_choices(Array& items){
    for(auto& item:items){
        auto& o=object(item);
        if(!o.contains("options"))continue;
        for(auto& option:std::get<Array>(o.at("options").data)){
            auto& fields=object(option);
            for(auto key:{"input","settings"})if(fields.contains(key))expand(fields.at(key),{});
        }
    }
}
Value project_editor(Value doc){
    history(doc,true);
    for(auto& p:std::get<Array>(object(doc).at("profiles").data)){
        layer_choices(p,true);
        inputs(p,[&](auto&,auto&,Value& v){expand(v,View(p)["operationInstances"]);});
    }
    return doc;
}
void collect_editor(Value& doc){
    history(doc,false);
    for(auto& p:std::get<Array>(object(doc).at("profiles").data)){
        layer_choices(p,false);
        std::map<string,Value> changed;
        inputs(p,[&](const string& idx,const string& port,Value& v){
            if(!View(v)[tag].p)return;
            auto d=split(v,port,required(View(doc)["actionIds"].at(std::stoul(idx))));
            auto& def=object(object(object(p)["operationInstances"])[d.ref]);
            if(def.contains("kind"))check(View(def.at("kind")).str()==View(d.fields.at("kind")).str()&&
                View(def.at("endpoint")).str()==port,"conflicting editor operation");
            else def=d.fields;
            auto& common=def["common"];
            auto& proposed=d.fields.at("common");
            if(json::write(common)!=json::write(proposed)){
                auto [it,added]=changed.emplace(d.ref,proposed);
                if(!added&&!orbit::same_settings(it->second,proposed)){
                    if(orbit::same_settings(common,it->second))it->second=proposed;
                    else check(orbit::same_settings(common,proposed),"inconsistent common settings");
                }
            }
            auto& locals=object(def["slots"]);
            for(auto& [id,value]:d.slots)locals[id]=std::move(value);
        });
        if(changed.empty())continue;
        for(auto& [ref,value]:changed)
            object(object(object(p).at("operationInstances")).at(ref))["common"]=value;
    }
}
}
