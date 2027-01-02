#include "config/orbit/readers.h"
#include "config/orbit/layer_conditions.h"
#include <set>
#include <algorithm>

namespace mapper::config::orbit {
namespace {
Object& fields(Value& v){
    if(!std::holds_alternative<Object>(v.data))v=Value{Object{}};
    return std::get<Object>(v.data);
}

}

// The device layout and calibration are shared. Bindings, operations and
// completion state are local, even for actions with the same stable ID.
Value project_layer(View doc,View layer){
    auto base=doc["profiles"].at(doc["profile"].integer());
    auto ids=doc["actionIds"];
    Object profile;
    for(const auto& [key,value]:base.object()){
        if(key=="behaviorLayers"||key=="touchBoard"||key=="bindings"||key=="params"||
           key=="operationInstances"||key=="stickDrafts"||key=="axisDrafts")continue;
        profile.emplace(key,value);
    }
    if(auto board=layer["touchBoard"];board.p)profile["touchBoard"]=*board.p;
    auto& rows=fields(profile["bindings"]);
    auto& params=fields(profile["params"]);
    auto& definitions=fields(profile["operationInstances"]);
    for(size_t n=0;n<ids.list().size();++n){
        const auto action=ids.at(n).str();
        const auto patch=layer["rows"][action];
        if(!patch["member"].flag()&&!patch["in"].p&&!patch["out"].p)continue;
        const auto i=std::to_string(n);
        auto& row=fields(rows[i]);
        for(const auto* tag:{"member","auto","clearedin","clearedout","deferOut"})
            if(auto value=patch[tag];value.p)row[tag]=*value.p;
        std::set<string> bound;
        for(string side:{"in","out"}){
            const auto ports=patch[side];
            require(!ports.p||ports.get<Array>(),"invalid-layer-ports",action);
            row[side]=ports.p?*ports.p:Value{Array{}};
            for(View port:ports.list())bound.insert(side+"|"+port.str());
        }
        for(auto& [key,saved]:patch["params"].object()){
            if(!bound.contains(key))continue;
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
    return Value{Object{{"history",Value{Object{}}},{"names",*doc["names"].p},{"actionIds",*ids.p},
        {"profile",Value{json::Number{"0"}}},{"profiles",Value{Array{Value{std::move(profile)}}}}}};
}

namespace {
using Diagnostic=Review::LayerDiagnostic;

void diagnostics(Review& result,const plan::Layer& rule,const Review& branch){
    auto report=[&](const string& action,const Issue& issue,Diagnostic::Kind kind){
        result.layer_diagnostics.push_back({rule.id,rule.label,action,issue,kind});
    };
    for(const auto& [action,notes]:branch.notes)
        for(const auto& note:notes)report(action,note,Diagnostic::Kind::Note);
    for(const auto& [action,error]:branch.compilation.rejected)
        report(action,error,Diagnostic::Kind::Rejected);
}

void merge(Review& result,Review branch,unsigned layer){
    auto& graph=result.compilation.graph;
    auto& other=branch.compilation.graph;
    const string prefix="layer/"+std::to_string(layer)+"/";
    // Each layer owns its recognizer state. Sharing an operation inside
    // this layer still creates just one processor for its subscribers.
    for(auto& [key,processor]:other.processors){
        auto node=std::make_shared<plan::Processor>(*processor);
        node->owner=prefix+key;
        graph.processors.emplace(node->owner,node);
    }
    for(auto& row:other.actions){
        row.layer=layer;
        for(auto& in:row.inputs){
            const auto& owner=in.processor->owner;
            in.processor=graph.processors.at(prefix+owner);
            in.binding=prefix+in.binding;
        }
        for(auto& out:row.outputs)out.binding=prefix+out.binding;
        graph.actions.push_back(std::move(row));
    }
    result.layer_ports.emplace(graph.layers.at(layer-1).id,std::move(branch.admitted));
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
        plan::Layer rule{key,id(layer["name"],"layer.name")};
        try{
            read_conditions(rule,layer,catalog,&graph);
            visit_conditions(layer,[&](View item,const string&){
                if(item["system"].p)return;
                auto port=item["port"].str();
                result.labels.emplace(catalog.resolve(port).endpoint,port);
            });
        }catch(const Failure& e){
            result.layer_diagnostics.push_back({key,rule.label,{},e.issue,Diagnostic::Kind::Unavailable});
            continue;
        }
        auto draft=project_layer(doc,layer);
        auto branch=inspect_base(draft,source);
        diagnostics(result,rule,branch);
        // A valid condition must still suspend the base when the player
        // has not assigned any complete actions to this layer yet.
        if(!branch.compilation.rejected.empty()&&!branch.compilation.graph.actions.empty()){
            Value accepted=*layer.p;
            auto& rows=fields(fields(accepted).at("rows"));
            for(const auto& [action,_]:branch.compilation.rejected)rows.erase(action);
            draft=project_layer(doc,accepted);
            branch=inspect_base(draft,source);
        }
        require(graph.actions.size()+branch.compilation.graph.actions.size()<=8192,
                "too-many-layer-actions",key);
        graph.layers.push_back(std::move(rule));
        merge(result,std::move(branch),unsigned(graph.layers.size()));
    }
}
}
