#include "config/workspace/layer_edit.h"
#include "config/workspace/surface_recall.h"
#include "config/orbit/readers.h"

namespace mapper::config::workspace {
namespace {
// A detached row includes the actual settings of both ends. It has no dependency
// on the source profile's instance table, automatic decisions or editor drafts.
struct Transfer {
    string action;
    std::array<std::vector<std::pair<string,Preset>>,2> links;
};

bool present(const Profile& p,const string& id){
    auto it=p.rows.find(id);
    if(it==p.rows.end())return false;
    const auto& row=it->second;
    return row.extra.contains("member")||!row.links[In].ports.empty()||!row.links[Out].ports.empty();
}
Transfer capture(const Profile& p,const string& id){
    Transfer value{id};
    if(!p.rows.contains(id))return value;
    for(auto side:sides){
        const auto& link=p.rows.at(id).links[side];
        for(auto& port:link.ports){
            auto preset=snapshot(p,side,link.settings.at(port));
            if(side==In&&View(preset.data)["touchInput"].p)
                orbit::resolve_surface_references(View(p.metadata)["touchBoard"],preset.data,port);
            value.links[side].emplace_back(port,std::move(preset));
        }
    }
    return value;
}
Object& overrides(Profile& p,const string& layer){
    return object(object(editable(p,layer)).at("rows"));
}
void preserve_dependents(Workspace& w,const Strings& ids){
    auto& p=w.current();
    const auto document=active_projection(w);
    for(View layer:View(p.metadata)["behaviorLayers"].list()){
        auto& patches=overrides(p,required(layer["id"]));
        const auto local=layer_profile(document,layer,p.connected);
        for(auto& id:ids){
            if(!present(local,id)||!patches.contains(id))continue;
            auto& patch=object(patches.at(id));
            auto transfer=capture(local,id);
            for(auto side:sides){
                patch[name(side)]=strings(local.rows.at(id).links[side].ports);
                for(auto& [port,preset]:transfer.links[side])
                    object(patch["params"])[name(side)+"|"+port]=std::move(preset.data);
            }
        }
    }
}
void remove_rows(Workspace& w,const string& source,const Strings& ids){
    auto& p=w.current();
    if(!source.empty()){
        auto& rows=overrides(p,source);
        for(const auto& id:ids)rows.erase(id);
        return;
    }
    preserve_dependents(w,ids);
    for(auto& id:ids){
        p.rows.erase(id);
        const string prefix=std::to_string(&w.find(id)-w.actions.data())+"|";
        std::erase_if(p.unused,[&](const auto& it){return it.first.starts_with(prefix);});
    }
    prune_instances(p);
}
void place(Workspace& w,const Transfer& value,bool move,bool carry,Result& result){
    auto& p=w.current();
    auto& action=w.find(value.action);
    check(!present(p,action.id),"target already contains action");
    auto& row=p.rows[action.id]=Row{};
    row.extra["member"]=Value{true};
    for(auto side:sides){
        if(!move&&!action.history[side].local_ports(p.layer_name).empty()){
            // Resolve after the entire batch, against the target's reservations.
            result.seeds[p.layer_name].insert(action.id);
            continue;
        }
        if(!carry)continue;
        for(auto& [port,preset]:value.links[side]){
            auto saved=preset;
            if(side==In&&View(saved.data)["touchInput"].p&&!View(saved.data)["passTouch"].flag()){
                auto plan=recall_surface(p,action.id,port,saved.data);
                check(plan.affected.empty(),"shared surface conflict");
                object(p.metadata)["touchBoard"]=std::move(plan.board);
            }
            auto& link=row.links[side];
            link.ports.push_back(port);
            link.settings.emplace(port,restore(p,saved));
        }
    }
    check_binding(p,action,row,BindingCheck::DeviceCopy);
}
}
// One transaction. Moving copies effective settings, not memory. Sharing
// reuses a stable action ID and resolves each target in its own library.
void assign_actions(Workspace& w,View cmd,Result& result){
    const auto mode=required(cmd["mode"]),source=cmd["from"].str();
    const bool move=mode=="move",remove=mode=="remove";
    check(move||remove||mode=="share","invalid assignment");
    const auto ids=list(cmd["actions"]);
    check(!ids.empty(),"missing actions");
    auto& base=w.current();
    Resources targets;
    for(View dest:cmd["targets"].list()){
        check(dest.get<string>()&&(dest.str()!=source||cmd["library"].flag())&&targets.insert(dest.str()).second,"invalid target");
        if(!dest.str().empty())find_layer(base,dest.str());
    }
    check(remove?targets.empty():move?targets.size()==1:!targets.empty(),"invalid target count");
    if(cmd["library"].flag())check(mode=="share"&&!cmd["carry"].flag()&&source.empty(),"invalid library import");
    std::vector<Transfer> values;
    in_layer(w,source,result,[&]{
        for(auto& id:ids){
            w.find(id);
            if(move||remove)check(present(base,id),"action is not in source layer");
            values.push_back(capture(base,id));
        }
    });
    if(move||remove)remove_rows(w,source,ids);
    for(auto& target:targets){
        if(!target.empty()){
            auto& rows=overrides(base,target);
            for(auto& id:ids)check(!rows.contains(id),"target already contains action");
        }
        in_layer(w,target,result,[&]{
            for(auto& value:values)
                place(w,value,move,move||cmd["carry"].flag(source.empty()),result);
        });
    }
    for(auto& id:ids)result.affected.push_back(Value{id});
}
}
