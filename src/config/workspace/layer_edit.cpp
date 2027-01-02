#include "config/workspace/layer_edit.h"
#include "config/orbit/readers.h"
#include "config/orbit/layer_conditions.h"

namespace mapper::config::workspace {
View find_layer(const Profile& p,const string& id){
    for(View layer:View(p.metadata)["behaviorLayers"].list())if(layer["id"].str()==id)return layer;
    throw std::invalid_argument("unknown operation layer");
}
void prune_instances(Profile& profile){
    // Unsubscribed instances from the base must not compete with a
    // remembered template for a different local configuration.
    Resources refs;
    for(auto& [_,row]:profile.rows)for(auto& [port,data]:row.links[In].settings)
        if(auto ref=View(data)["instanceId"];ref.p)refs.insert(required(ref));
    std::erase_if(profile.instances,[&](const auto& pair){return !refs.contains(pair.first);});
}

Profile layer_profile(View document,View layer,const orbit::SourceLayout* source){
    auto projection=orbit::project_layer(document,layer);
    auto local=decode(projection);
    auto& profile=local.current();
    profile.connected=source;
    profile.layer_name=library_key(layer);
    prune_instances(profile);
    return std::move(profile);
}
Value& editable(Profile& p,const string& id){
    auto& layers=std::get<Array>(object(p.metadata).at("behaviorLayers").data);
    for(auto& layer:layers)if(View(layer)["id"].str()==id)return layer;
    throw std::invalid_argument("unknown operation layer");
}
namespace {
bool equal(const Value& a,const Value& b){return json::write(a)==json::write(b);}

}
// Preserve unedited drafts while committing local bindings and templates.
void commit_rows(Profile& base,const string& id,const Profile& old,const Profile& local,bool dictionaries){
    auto& layer=object(editable(base,id));
    auto board=View(local.metadata)["touchBoard"],prior=View(old.metadata)["touchBoard"];
    if(board.p&&(!prior.p||!equal(*board.p,*prior.p)))layer["touchBoard"]=*board.p;
    auto& rows=object(layer.at("rows"));
    const Row empty;
    for(auto& [key,row]:local.rows){
        const auto& before=old.rows.contains(key)?old.rows.at(key):empty;
        auto patch=[&]()->Object& {return object(rows[key]);};
        // A new layer assignment owns both ends, even when only one has
        // been chosen. Missing ends remain empty.
        const bool joining=!old.rows.contains(key)&&
            (row.extra.contains("member")||!row.links[In].ports.empty()||!row.links[Out].ports.empty());
        if(joining)patch()["member"]=Value{true};
        for(auto side:sides){
            auto& prev=before.links[side];
            auto& next=row.links[side];
            if(joining||prev.ports!=next.ports || (View(row.automatic)[name(side)].p&&!View(before.automatic)[name(side)].p))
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
    if(!dictionaries)return;
    // These are profile/device dictionaries, never layer settings.
    for(const auto* field:{"gameNames","gameWords","layout"})
        if(auto v=View(local.metadata)[field];v.p)object(base.metadata)[field]=*v.p;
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
    if(op=="assign")return assign_actions(w,cmd,result);
    if(op=="forget"||op=="create")return command(w,cmd,result);
    if(op=="promotePad"){
        in_layer(w,id,result,[&]{promote_pad(w,cmd,result);});
        return;
    }
    if(id.empty()||op=="table")return command(w,cmd,result);
    check(op=="bind"||op=="quick"||op=="clear"||op=="resume"||op=="instance","unsupported layer operation");
    const auto scope=find_layer(w.current(),id);
    Resources gates;
    if(op=="quick")orbit::visit_conditions(scope,[&](View c,const string& event){
        if(event=="hold"&&!c["system"].p)gates.insert(required(c["port"]));
    });
    in_layer(w,id,result,[&]{
        if(op=="quick")quick(w,cmd,result,gates);
        else command(w,cmd,result);
    });
}
void complete_all(Workspace& w,Result& result){
    complete(w,result);
    Resources ids,keys;
    for(View layer:View(w.current().metadata)["behaviorLayers"].list()){
        const auto id=required(layer["id"]);
        check(ids.insert(id).second&&keys.insert(library_key(layer)).second,"duplicate operation layer");
        if(!layer["rows"].object().empty())in_layer(w,id,result,[&]{complete(w,result);});
    }
}
void defer_library_output(Profile& p,const string& action,const string& key){
    const Row empty;
    const auto& row=p.rows.contains(action)?p.rows.at(action):empty;
    const bool in=!row.links[In].ports.empty(),out=!row.links[Out].ports.empty();
    if(key.empty()&&in&&!out&&!row.links[Out].cleared)p.rows.at(action).defer=true;
    for(View layer:View(p.metadata)["behaviorLayers"].list()){
        if(library_key(layer)!=key)continue;
        const auto patch=layer["rows"][action];
        if(!patch.p||patch["clearedout"].flag())continue;
        if(!patch["in"].list().empty()&&patch["out"].list().empty())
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
        orbit::plan::Layer rule{id,title};
        orbit::read_conditions(rule,draft,orbit::Catalog(p.metadata,p.connected));
        Object saved{{"id",Value{id}},{"name",Value{title}},{"rows",Value{Object{}}}};
        if(draft["libraryKey"].p)saved["libraryKey"]=Value{library_key(draft)};
        if(draft["conditions"].p)saved["conditions"]=*draft["conditions"].p;
        else for(const auto* k:{"mode","port","threshold"})if(draft[k].p)saved[k]=*draft[k].p;
        layers.insert(layers.begin(),Value{std::move(saved)});
    }
}
}
