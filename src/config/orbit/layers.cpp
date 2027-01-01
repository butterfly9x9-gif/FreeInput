#include "config/orbit/readers.h"
#include "config/orbit/parameters.h"
#include "config/orbit/layer_conditions.h"
#include <set>
#include <algorithm>

namespace mapper::config::orbit {
namespace {
Object& fields(Value& v){
    if(!std::holds_alternative<Object>(v.data))v=Value{Object{}};
    return std::get<Object>(v.data);
}

// The physical processor and its local recognizers have different lifetimes.
// Form dependency groups from actual subscriptions, never from unused drafts.
void include_peers(View base,const Object& profile,const std::map<string,string>& index,
                   std::set<string>& dirty){
    const View rows(profile.at("bindings")),params(profile.at("params"));
    struct Membership {
        std::set<string> subscribers;
        std::map<string,std::set<string>> before,after;
    };
    std::map<string,Membership> groups;
    for(auto& [_,i]:index){
        auto collect=[&](View row,View settings,bool prior){
            for(View port:row["in"].list()){
                auto binding=settings[i+"|in|"+port.str()];
                auto ref=binding["instanceId"].str();
                if(ref.empty())continue;
                auto& group=groups[ref];
                group.subscribers.insert(i);
                for(View slot:binding["slotIds"].list())
                    (prior?group.before:group.after)[i].insert(slot.str());
            }
        };
        collect(base["bindings"][i],base["params"],true);
        collect(rows[i],params,false);
    }
    const View projected(profile.at("operationInstances"));
    for(auto& [ref,group]:groups){
        const auto old=base["operationInstances"][ref],next=projected[ref];
        const bool arbitrate=next["kind"].str()=="ranges"||
            (next["kind"].str()=="gestures"&&next["common"]["exclusive"].flag());
        const bool changed=!same_settings(old["common"],next["common"])||
            (arbitrate&&(group.before!=group.after||!same_settings(old["slots"],next["slots"])));
        if(changed)dirty.insert(group.subscribers.begin(),group.subscribers.end());
    }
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
    std::set<string> dirty;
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
        const bool member=View(patch)["member"].flag();
        if(!bound&&!(local_only&&member))continue;
        if(member&&local_only){
            row["member"]=Value{true};
            if(!bound)for(auto side:{"in","out"})row[side]=Value{Array{}};
        }
        if(member&&!local_only&&View(patch)["in"].get<Array>()&&View(patch)["in"].list().empty()&&
            View(patch)["out"].get<Array>()&&View(patch)["out"].list().empty())continue;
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
    if(!local_only)include_peers(base,profile,index,dirty);
    std::set<string> own(rule.overrides.begin(),rule.overrides.end());
    for(auto& [action,i]:index)if(dirty.contains(i)&&!own.contains(action))rule.peers.push_back(action);
    std::erase_if(rows,[&](auto& entry){return !dirty.contains(entry.first);});
    return Value{Object{{"history",Value{Object{}}},{"names",*doc["names"].p},{"actionIds",*ids.p},
        {"profile",Value{json::Number{"0"}}},{"profiles",Value{Array{Value{std::move(profile)}}}}}};
}

namespace {
using Diagnostic=Review::LayerDiagnostic;

// A draft is not an ownership claim. Project first so the compiler can check
// the complete effective row, then admit only live rows and explicit mutes.
void admit(Review& result,plan::Layer& rule,View patch,const Review& branch){
    std::set<string> live;
    for(const auto& action:branch.compilation.graph.actions)live.insert(action.id);
    auto report=[&](const string& action,const Issue& issue,Diagnostic::Kind kind){
        result.layer_diagnostics.push_back({rule.id,rule.label,action,issue,kind});
    };
    for(const auto& [action,notes]:branch.notes)
        for(const auto& note:notes)report(action,note,Diagnostic::Kind::Note);
    for(const auto& [action,error]:branch.compilation.rejected)
        report(action,error,Diagnostic::Kind::Rejected);
    std::erase_if(rule.overrides,[&](const string& action){
        if(live.contains(action))return false;
        const auto row=patch["rows"][action];
        auto empty=[](View v){return v.get<Array>()&&v.list().empty();};
        if(empty(row["in"])&&empty(row["out"]))rule.disabled.push_back(action);
        else if(!branch.compilation.rejected.contains(action))
            report(action,{"incomplete","bindings",{}},Diagnostic::Kind::Rejected);
        return true;
    });
    std::erase_if(rule.peers,[&](const string& action){return !live.contains(action);});
}

void merge(Review& result,Review branch,unsigned layer){
    auto& graph=result.compilation.graph;
    auto& other=branch.compilation.graph;
    const string prefix="layer/"+std::to_string(layer)+"/";
    // Reuse an unchanged physical processing stage only by its own stable
    // identity. Each branch still has its own subscriptions and destinations.
    std::set<string> inherited;
    for(const auto& row:other.actions){
        const auto baseRow=result.admitted.find(row.id);
        if(baseRow==result.admitted.end())continue;
        const auto& ports=branch.admitted.at(row.id).inputs;
        for(const auto& in:row.inputs){
            const auto& proc=*in.processor;
            if(!proc.channel.motion&&!proc.channel.stick)continue;
            auto found=graph.processors.find(proc.owner);
            if(found==graph.processors.end()||found->second->endpoint!=proc.endpoint||
               found->second->operation!=proc.operation)continue;
            auto settings=[&](const auto& items)->View{
                for(const auto& item:items)if(item.owner==proc.owner)return item.settings;
                return {};
            };
            auto prior=settings(baseRow->second.inputs),next=settings(ports);
            if(!prior.p||!next.p)continue;
            // Local pose / range parameters are owned by subscriptions.
            if(next["instanceId"].p&&next["instanceId"].str()==prior["instanceId"].str()){
                prior=prior["operationTemplate"]["common"];
                next=next["operationTemplate"]["common"];
            }
            if(same_settings(prior,next))inherited.insert(proc.owner);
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
        auto draft=project_layer(doc,layer,rule);
        if(rule.overrides.empty())continue;
        auto branch=inspect_base(View(draft),source);
        const auto attempted=rule.overrides.size();
        admit(result,rule,layer,branch);
        // Rejected rows cannot lend their templates to an accepted sibling.
        if(attempted!=rule.overrides.size()&&(!rule.peers.empty()||!rule.overrides.empty())){
            Value accepted=*layer.p;
            auto& rows=fields(fields(accepted).at("rows"));
            std::set<string> keep(rule.overrides.begin(),rule.overrides.end());
            std::erase_if(rows,[&](const auto& row){return !keep.contains(row.first);});
            rule.peers.clear();
            rule.overrides.clear();
            draft=project_layer(doc,accepted,rule);
            branch=inspect_base(draft,source);
            std::set<string> live;
            for(const auto& action:branch.compilation.graph.actions)live.insert(action.id);
            std::erase_if(rule.peers,[&](auto& action){return !live.contains(action);});
            std::erase_if(rule.overrides,[&](auto& action){return !live.contains(action);});
        }
        if(rule.overrides.empty()&&rule.disabled.empty())continue;
        require(graph.actions.size()+branch.compilation.graph.actions.size()<=8192,
                "too-many-layer-actions",key);
        graph.layers.push_back(std::move(rule));
        merge(result,std::move(branch),unsigned(graph.layers.size()));
    }
}
}
