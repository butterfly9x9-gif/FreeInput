#include "config/orbit/readers.h"
#include <set>
#include <algorithm>

namespace mapper::config::orbit {
namespace {
Object& fields(Value& v){
    if(!std::holds_alternative<Object>(v.data))v=Value{Object{}};
    return std::get<Object>(v.data);
}

}

// Overlay changes are addressed by stable action ID, never by display order.
// Materialize only the input operations connected to changed rows. A shared
// gesture/range recognizer must see its peers when it is recompiled.
Value project_layer(View doc,View layer,plan::Layer& rule,bool local_only){
    auto base=doc["profiles"].at(doc["profile"].integer());
    auto ids=doc["actionIds"];
    Object profile=base.object();
    profile.erase("behaviorLayers");
    if(auto board=layer["touchBoard"];board.p)profile["touchBoard"]=*board.p;
    auto& rows=fields(profile["bindings"]);
    auto& params=fields(profile["params"]);
    auto& definitions=fields(profile["operationInstances"]);
    std::map<string,string> index;
    for(size_t i=0;i<ids.list().size();++i)index.emplace(ids.at(i).str(),std::to_string(i));
    std::set<string> dirty,operations;
    for(auto& [action,patch]:layer["rows"].object()){
        if(!index.contains(action))continue;
        auto& i=index.at(action);
        // A saved knob draft without a subscribed port has no runtime claim.
        auto& row=fields(rows[i]);
        bool bound=View(patch)["in"].p||View(patch)["out"].p;
        for(auto& [key,_]:View(patch)["params"].object()){
            const auto split=key.find('|');
            require(split!=string::npos,"invalid-layer-params",key);
            if(auto it=row.find(key.substr(0,split));it!=row.end())
                for(View port:View(it->second).list())if(port.str()==key.substr(split+1))bound=true;
        }
        if(!bound)continue;
        // Completion metadata belongs to the individual layer. Do not
        // release an inherited automatic choice as if it were made here.
        for(const auto* tag:{"auto","clearedin","clearedout","deferOut"}){
            row.erase(tag);
            if(auto value=View(patch)[tag];value.p)row[tag]=*value.p;
        }
        dirty.insert(i);
        rule.overrides.push_back(action);
        for(string side:{"in","out"}){
            auto ports=View(patch)[side];
            if(ports.p){
                require(ports.get<Array>(),"invalid-layer-ports",action);
                row[side]=*ports.p;
            }else row.try_emplace(side,Value{Array{}});
        }
        for(auto& [key,saved]:View(patch)["params"].object()){
            require((key.starts_with("in|")||key.starts_with("out|"))&&View(saved).get<Object>(),
                    "invalid-layer-params",key);
            Value v=saved;
            auto def=View(saved)["operationTemplate"];
            if(def.p){
                auto ref=id(View(saved)["instanceId"],key);
                auto& instance=fields(definitions[ref]);
                for(auto attr:{"kind","endpoint","common"}){
                    require(def[attr].p,"invalid-layer-operation",ref);
                    instance[attr]=*def[attr].p;
                }
                auto& slots=fields(instance["slots"]);
                for(auto& [slot,value]:def["slots"].object())slots[slot]=value;
                fields(v).erase("operationTemplate");
            }
            params[i+"|"+key]=std::move(v);
        }
    }
    // Include peers from both sides of a rebind, even after a slot is removed.
    std::map<string,std::set<string>> peers;
    for(auto view:{base["params"],View(profile.at("params"))}){
        for(auto& [key,param]:view.object()){
            auto ref=View(param)["instanceId"].str();
            if(ref.empty())continue;
            // Independent gesture slots own their own press cycles. Rebuilding
            // a sibling on layer entry would discard a held key's timer.
            const auto old=base["operationInstances"][ref];
            const auto next=View(profile.at("operationInstances"))[ref];
            if(next["kind"].str()=="gestures"&&!old["common"]["exclusive"].flag()&&
               !next["common"]["exclusive"].flag())continue;
            peers[ref].insert(key.substr(0,key.find('|')));
        }
    }
    for(bool more=!local_only;more;){
        more=false;
        for(auto& [ref,group]:peers){
            if(operations.contains(ref))continue;
            if(std::ranges::any_of(group,[&](auto& i){return dirty.contains(i);})){
                operations.insert(ref);
                dirty.insert(group.begin(),group.end());
                more=true;
            }
        }
    }
    std::set<string> own(rule.overrides.begin(),rule.overrides.end());
    for(auto& [action,i]:index)if(dirty.contains(i)&&!own.contains(action))rule.peers.push_back(action);
    std::erase_if(rows,[&](auto& entry){return !dirty.contains(entry.first);});
    return Value{Object{{"history",Value{Object{}}},{"names",*doc["names"].p},{"actionIds",*ids.p},
        {"profile",Value{json::Number{"0"}}},{"profiles",Value{Array{Value{std::move(profile)}}}}}};
}

namespace {
void merge(Review& result,Review branch,unsigned layer,View patch){
    auto& graph=result.compilation.graph;
    auto& other=branch.compilation.graph;
    const string prefix="layer/"+std::to_string(layer)+"/";
    // Preserve the ongoing integrator (including multi-sample report time)
    // when only the destination changes. Never pool independent bindings.
    std::set<string> inherited;
    for(auto& row:other.actions){
        const auto change=patch["rows"][row.id];
        if(change["in"].p)continue;
        for(const auto& in:row.inputs){
            const auto& proc=*in.processor;
            if(proc.operation!=plan::Operation::Direct||!proc.channel.motion||
               !graph.processors.contains(proc.owner))continue;
            bool edited=false;
            for(auto& [name,_]:change["params"].object())if(name.starts_with("in|"))edited=true;
            if(!edited)inherited.insert(proc.owner);
        }
    }
    for(auto& [key,processor]:other.processors){
        if(inherited.contains(key))continue;
        auto node=std::make_shared<plan::Processor>(*processor);
        node->owner=prefix+key;
        graph.processors.emplace(node->owner,node);
    }
    for(auto& row:other.actions){
        row.layer=layer;
        for(auto& in:row.inputs){
            const auto& owner=in.processor->owner;
            in.processor=graph.processors.at(inherited.contains(owner)?owner:prefix+owner);
            in.binding=prefix+in.binding;
        }
        for(auto& out:row.outputs)out.binding=prefix+out.binding;
        graph.actions.push_back(std::move(row));
    }
    result.labels.merge(branch.labels);
}
}

void append_layers(Review& result,View doc,const SourceLayout* source){
    auto profile=doc["profiles"].at(doc["profile"].integer());
    auto layers=profile["behaviorLayers"];
    if(!layers.p)return;
    require(layers.get<Array>()&&layers.list().size()<=16&&doc["actionIds"].get<Array>(),
            "invalid-layers","behaviorLayers");
    auto& graph=result.compilation.graph;
    Catalog catalog(profile,source);
    std::set<string> ids;
    for(View layer:layers.list()){
        auto key=id(layer["id"],"layer.id");
        require(ids.insert(key).second&&layer["rows"].get<Object>(),"invalid-layer",key);
        auto port=id(layer["port"],"layer.port");
        auto mode=layer["mode"].str();
        require(mode=="hold"||mode=="toggle","invalid-layer-mode",key);
        int percent=bounded(layer,"threshold",20,1,100);
        plan::Layer rule{key,id(layer["name"],"layer.name")};
        try{
            auto field=catalog.resolve(port);
            using Type=runtime::Channel::Type;
            require(field.type==Type::Key||field.type==Type::Axis||field.type==Type::Trigger,
                    "invalid-layer-source",port);
            rule.trigger=catalog.layout.source(port);
            rule.endpoint=field.endpoint;
            result.labels.emplace(field.endpoint,port);
        }catch(const Failure& e){
            result.notes[""].push_back({"layer-unavailable",rule.label,port});
            continue;
        }
        rule.toggle=mode=="toggle";
        rule.enter=percent/100.;
        rule.leave=std::max(.005,rule.enter-.03);
        auto draft=project_layer(doc,layer,rule);
        if(rule.overrides.empty())continue;
        auto branch=inspect_base(View(draft),source);
        for(auto& [action,error]:branch.compilation.rejected){
            if(error.code!="incomplete")result.notes[action].push_back({"layer-invalid",rule.label,error.code});
        }
        require(graph.actions.size()+branch.compilation.graph.actions.size()<=8192,
                "too-many-layer-actions",key);
        result.layer_ports.emplace(key,std::move(branch.input_ports));
        graph.layers.push_back(std::move(rule));
        merge(result,std::move(branch),unsigned(graph.layers.size()),layer);
    }
}
}
