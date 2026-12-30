#include "config/workspace/layer_edit.h"
#include "config/orbit/readers.h"

namespace mapper::config::workspace {
View find_layer(const Profile& p,const string& id){
    for(View layer:View(p.metadata)["behaviorLayers"].list())if(layer["id"].str()==id)return layer;
    throw std::invalid_argument("unknown operation layer");
}
namespace {
void prune_instances(Profile& profile){
    // Unsubscribed instances from the base must not compete with a
    // remembered template for a different local configuration.
    Resources refs;
    for(auto& [_,row]:profile.rows)for(auto& [port,data]:row.links[In].settings)
        if(auto ref=View(data)["instanceId"];ref.p)refs.insert(required(ref));
    std::erase_if(profile.instances,[&](const auto& pair){return !refs.contains(pair.first);});
}

// Only a first explicit binding requests new completion. Opening a profile,
// adjusting an existing knob or merely creating a layer keeps inheritance.
void request_layer_defaults(Workspace& w,View patches,View prior){
    auto& profile=w.current();
    bool detached=false;
    for(auto& [id,row]:profile.rows){
        auto patch=patches[id],old=prior[id];
        if(old["in"].p||old["out"].p||!old["params"].object().empty())continue;
        for(auto side:sides){
            if(patch[name(side)].p||patch[name(opposite(side))].list().empty())continue;
            auto& link=row.links[side];
            if(link.ports.size()!=1||link.cleared||row.defer)continue;
            const auto& port=link.ports.front();
            if(patch["params"][name(side)+"|"+port].p)continue;
            const auto& history=w.find(id).history[side].options;
            const auto it=history.find(port);
            if(it==history.end())continue;
            auto matching=it->second.preferred(profile.layer_name);
            if(matching.empty()||!it->second.entries()[matching.front()].origins.contains(profile.layer_name))continue;
            if(matching.size()==1&&snapshot(profile,side,link.settings.at(port))==it->second.at(matching.front()))continue;
            // Re-enter the same compatibility and reservation solver used for
            // an empty end. Never directly attach a preferred candidate here.
            link={};
            detached=true;
        }
    }
    if(detached)prune_instances(profile);
}
}
Profile layer_profile(View document,View layer,const orbit::SourceLayout* source){
    orbit::plan::Layer rule;
    auto projection=orbit::project_layer(document,layer,rule,true);
    auto local=decode(projection);
    auto& profile=local.current();
    profile.connected=source;
    profile.layer_name=required(layer["name"]);
    prune_instances(profile);
    return std::move(profile);
}
namespace {
Value& editable(Profile& p,const string& id){
    auto& layers=std::get<Array>(object(p.metadata).at("behaviorLayers").data);
    for(auto& layer:layers)if(View(layer)["id"].str()==id)return layer;
    throw std::invalid_argument("unknown operation layer");
}
bool equal(const Value& a,const Value& b){return json::write(a)==json::write(b);}

// Commit only changed ports. Unmodified ends remain live references to the
// base. The template embedded in each preset is local to this branch.
void commit_rows(Profile& base,const string& id,const Profile& old,const Profile& local){
    auto& rows=object(object(editable(base,id)).at("rows"));
    const Row empty;
    for(auto& [key,row]:local.rows){
        const auto& before=old.rows.contains(key)?old.rows.at(key):empty;
        auto patch=[&]()->Object& {return object(rows[key]);};
        for(auto side:sides){
            auto& prev=before.links[side];
            auto& next=row.links[side];
            if(prev.ports!=next.ports || (View(row.automatic)[name(side)].p&&!View(before.automatic)[name(side)].p))
                patch()[name(side)]=strings(next.ports);
            if(prev.cleared!=next.cleared){
                if(next.cleared)patch()["cleared"+name(side)]=Value{true};
                else patch().erase("cleared"+name(side));
            }
            for(auto& port:next.ports){
                auto saved=snapshot(local,side,next.settings.at(port));
                if(prev.settings.contains(port)&&equal(saved.data,snapshot(old,side,prev.settings.at(port)).data))
                    continue;
                if(auto binding=View(next.settings.at(port))["bindingId"];binding.p)
                    object(saved.data)["bindingId"]=*binding.p;
                object(patch()["params"])[name(side)+"|"+port]=std::move(saved.data);
            }
        }
        if(!equal(before.automatic,row.automatic)){
            if(View(row.automatic).object().empty())patch().erase("auto");
            else patch()["auto"]=row.automatic;
        }
        if(row.extra.contains("member"))patch()["member"]=row.extra.at("member");
        if(before.defer!=row.defer)patch()["deferOut"]=Value{row.defer};
    }
    // These are profile/device dictionaries, never layer settings.
    for(const auto* field:{"gameNames","gameWords","layout"})
        if(auto v=View(local.metadata)[field];v.p)object(base.metadata)[field]=*v.p;
}
}
void in_layer(Workspace& w,const string& id,Result& result,const std::function<void()>& edit){
    if(id.empty()){edit();return;}
    auto& base=w.current();
    const auto scope=find_layer(base,id);
    const auto original=layer_profile(active_projection(w),scope,base.connected);
    const auto first=result.pending.size(),warnings=result.notices.size();
    Profile local=original;
    // Scoped operations may extend the action catalog, never replace the profile.
    std::swap(base,local);
    try {
        edit();
        validate_ownership(base);
    } catch(...){
        std::swap(base,local);
        throw;
    }
    std::swap(base,local);
    commit_rows(base,id,original,local);
    for(size_t i=first;i<result.pending.size();++i)object(result.pending[i])["layer"]=Value{id};
    for(size_t i=warnings;i<result.notices.size();++i)object(result.notices[i])["layer"]=Value{id};
}
void scoped_command(Workspace& w,View cmd,Result& result){
    const auto id=cmd["layer"].str(),op=cmd["op"].str();
    if(id.empty()||op=="table")return command(w,cmd,result);
    check(op=="bind"||op=="quick"||op=="clear"||op=="resume"||op=="instance","unsupported layer operation");
    const auto scope=find_layer(w.current(),id);
    const auto gate=scope["mode"].str("hold")=="hold"?scope["port"].str():string{};
    in_layer(w,id,result,[&]{
        if(op=="quick")quick(w,cmd,result,gate);
        else command(w,cmd,result);
    });
}
void complete_all(Workspace& w,Result& result,View previous){
    complete(w,result);
    std::map<string,View> prior;
    View existing;
    for(View p:previous["profiles"].list())if(p["profileId"].str()==w.current().id){existing=p;break;}
    for(View layer:existing["behaviorLayers"].list())prior.emplace(layer["id"].str(),layer["rows"]);
    Resources ids;
    for(View layer:View(w.current().metadata)["behaviorLayers"].list()){
        const auto id=required(layer["id"]);
        check(ids.insert(id).second,"duplicate operation layer");
        const auto patches=layer["rows"];
        if(!patches.object().empty())
            in_layer(w,id,result,[&]{
                if(existing.p)request_layer_defaults(w,patches,prior[id]);
                complete(w,result);
            });
    }
}
void defer_library_output(Profile& p,const string& action){
    const Row empty;
    const auto& row=p.rows.contains(action)?p.rows.at(action):empty;
    const bool in=!row.links[In].ports.empty(),out=!row.links[Out].ports.empty();
    if(in&&!out&&!row.links[Out].cleared)p.rows.at(action).defer=true;
    for(View layer:View(p.metadata)["behaviorLayers"].list()){
        const auto patch=layer["rows"][action];
        if(!patch.p||patch["clearedout"].flag())continue;
        auto filled=[&](const string& side,bool inherited){
            return patch[side].p?!patch[side].list().empty():inherited;
        };
        if(filled("in",in)&&!filled("out",out))
            object(object(object(editable(p,layer["id"].str())).at("rows")).at(action))["deferOut"]=Value{true};
    }
}
void stage_layers(Workspace& w,View definitions){
    if(!definitions.p)return;
    check(definitions.get<Array>(),"invalid layer definitions");
    auto& p=w.current();
    auto& meta=object(p.metadata);
    auto& value=meta.try_emplace("behaviorLayers",Value{Array{}}).first->second;
    auto& layers=std::get<Array>(value.data);
    for(View draft:definitions.list()){
        const auto id=required(draft["id"]),title=required(draft["name"]);
        check(layers.size()<16&&title!="基础层"&&draft["rows"].object().empty(),"invalid new layer");
        for(View l:layers)check(l["id"].str()!=id&&l["name"].str()!=title,"duplicate operation layer");
        const auto mode=required(draft["mode"]),port=required(draft["port"]);
        check(mode=="hold"||mode=="toggle","invalid activation mode");
        const int threshold=draft["threshold"].integer(20);
        check(threshold>0&&threshold<=100,"invalid threshold");
        auto field=orbit::Catalog(p.metadata,p.connected).resolve(port);
        using Type=orbit::runtime::Channel::Type;
        check(field.type==Type::Key||field.type==Type::Axis||field.type==Type::Trigger,"invalid layer control");
        layers.insert(layers.begin(),Value{Object{{"id",Value{id}},{"name",Value{title}},{"port",Value{port}},
            {"mode",Value{mode}},{"threshold",number(threshold)},{"rows",Value{Object{}}}}});
    }
}
}
