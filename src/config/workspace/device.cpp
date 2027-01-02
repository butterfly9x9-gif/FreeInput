#include "config/workspace/layer_edit.h"
#include "config/orbit/layer_conditions.h"
#include "config/orbit/readers.h"

namespace mapper::config::workspace {
namespace {
bool same(View d, View other) {
    return !d["key"].str().empty() && d["key"].str()==other["key"].str() &&
           d["signature"].str()==other["signature"].str();
}
// Enumerate and rewrite dependencies through the same visitor. A missing
// chord member or activation key invalidates the binding as a whole.
template<class F>
void references(Value& params, F visit) {
    auto members=[&](Object& p) {
        if (auto it=p.find("members");it!=p.end())
            for (auto& v:std::get<Array>(it->second.data)) visit(v);
    };
    auto& data=object(params);
    members(data);
    if (data.contains("op")&&View(data.at("op")).get<Object>()) references(data.at("op"),visit);
    if (View(params)["motion"]["activation"].p) {
        auto& gate=object(object(data.at("motion")).at("activation"));
        members(gate);
        if (gate.contains("key")&&!View(gate.at("key")).str().empty()) visit(gate.at("key"));
    }
    if (View(params)["touchInput"].get<Array>())
        for (auto& item:std::get<Array>(data.at("touchInput").data)) references(item,visit);
}
template<class F>
void dependencies(Profile& p,Value& data,F visit) {
    auto ref=View(data)["instanceId"].str();
    if (ref.empty()) return references(data,visit);
    auto& def=object(p.instances.at(ref));
    if (def.contains("common")) references(def.at("common"),visit);
    for (const auto& slot:list(View(data)["slotIds"])) references(object(def.at("slots")).at(slot),visit);
}
// Device conversion may preserve an existing rejected row, but never
// authorize it, discard it, or introduce a different failure.
using Drafts=std::map<string,orbit::Issue>;
Drafts rejected_rows(Workspace& w,const Profile& local){
    Drafts issues;
    for(const auto& [id,row]:local.rows){
        try { check_binding(local,w.find(id),row,BindingCheck::DeviceCopy); }
        catch(const orbit::Failure& e){issues.emplace(id,e.issue);}
    }
    return issues;
}
void remap(Workspace& w,Profile& original,Profile& next,const Drafts& prior,const orbit::Catalog& target,
           const std::map<string,string>& mapped){
    // Reject/remove first using the original references. Rewrite shared
    // definitions once so A<->B swaps are safe across multiple actions.
    auto& meta=object(next.metadata);
    Resources adjusted;
    auto rewrite=[&](Value& v){ v=Value{mapped.at(required(v))}; };
    for (auto& [id,row]:next.rows) {
        auto& input=row.links[In];
        Binding replacement;
        replacement.cleared=input.cleared;
        for (auto& port:input.ports) {
            Value data=input.settings.at(port);
            bool remove=mapped.at(port).empty();
            dependencies(original,data,[&](Value& v){remove=remove || mapped.at(required(v)).empty();});
            if (remove) { replacement.cleared=true; continue; }
            auto to=mapped.at(port);
            auto ref=View(data)["instanceId"].str();
            if (ref.empty()) references(data,rewrite);
            else {
                auto& def=object(next.instances.at(ref));
                def["endpoint"]=Value{to};
                if (adjusted.insert(ref).second && def.contains("common")) references(def.at("common"),rewrite);
                for (auto& slot:list(View(data)["slotIds"]))
                    references(object(def.at("slots")).at(slot),rewrite);
            }
            if (input.implicit.contains(port)) replacement.implicit.insert(to);
            replacement.ports.push_back(to);
            replacement.settings.emplace(to,std::move(data));
        }
        input=std::move(replacement);
        if (View(row.automatic)["in"].p) row.automatic=Value{Object{}};
    }
    if(auto it=meta.find("touchBoard");it!=meta.end()&&View(it->second)["zones"].get<Array>()){
        for(auto& zone:std::get<Array>(object(it->second).at("zones").data)){
            auto& area=object(zone);
            if(!area.contains("input"))continue;
            auto& input=object(area.at("input"));
            if(!input.contains("gestures"))continue;
            for(auto& [_,gesture]:object(input.at("gestures"))){
                if(auto members=object(gesture).find("members");members!=object(gesture).end()){
                    auto& keys=std::get<Array>(members->second.data);
                    std::erase_if(keys,[&](auto& key){
                        auto port=required(key);
                        if(mapped.contains(port))return mapped.at(port).empty();
                        try{target.resolve(port);return false;}catch(const orbit::Failure&){return true;}
                    });
                    for(auto& key:keys)if(mapped.contains(required(key)))rewrite(key);
                }
            }
        }
    }
    // A shared IMU port can carry both posture and quaternion bindings.
    // Copy their parameters intact. Inspection checks each processor against
    // the actual sensors before execution, including after reconnect.
    validate_ownership(next);
    for(const auto& [id,issue]:rejected_rows(w,next)){
        const auto it=prior.find(id);
        if(it==prior.end()||it->second.code!=issue.code||it->second.field!=issue.field||
           it->second.detail!=issue.detail)throw orbit::Failure(issue.code,issue.field,issue.detail);
    }
}
}
void device(Workspace& w,View cmd,Result& result) {
    auto d=cmd["controller"];
    auto kind=required(d["kind"]);
    check(d["ports"].get<Array>() && !d["temporary"].flag() && d["temporary"].num()==0,"missing stable controller");
    auto& original=w.current();
    auto prev=View(original.metadata)["controller"];
    auto library=View(original.metadata)["libraryId"].str();
    std::optional<size_t> existing;
    for (size_t i=0;i<w.profiles.size();++i) {
        auto& p=w.profiles[i];
        if (&original!=&p && (library.empty()||View(p.metadata)["libraryId"].str()!=library)) continue;
        if (same(d,View(p.metadata)["controller"])) {
            check(!existing,"ambiguous device variant");
            existing=i;
        }
    }
    if (existing) { w.active=*existing; return; }
    Profile prior=original;
    prior.connected=nullptr;
    Profile next=prior;
    next.id=uuid();
    auto& meta=object(next.metadata);
    meta["controller"]=*d.p;
    auto& layout=object(meta["layout"]);
    bool same_layout=kind==prev["kind"].str(View(original.metadata)["layout"]["device"].str()) &&
                     (kind!="通用 HID" || same(d,prev) || !prev.p);
    layout["device"]=Value{kind};
    if (!same_layout) object(layout["boards"])[kind]=Value{Object{}};
    // The client may supply the visible board (labels, positions, split axes).
    // All resource and dependency checks still use the target catalog.
    if(cmd["board"].p)object(layout["boards"])[kind]=Value{fields(cmd["board"])};
    orbit::Catalog source(original.metadata),target(next.metadata);
    std::map<string,Resources> refs,scopes,gates,owners_by_port;
    std::map<string,Profile> branches;
    Resources without_gravity;
    const bool check_gravity=cmd["review"].flag() && target.capable("gyro") && !target.capable("accel");
    Array drafts;
    std::map<string,Drafts> rejected;
    auto collect=[&](Profile& local,const string& layer,const string& label){
        const auto& errors=rejected.emplace(layer,rejected_rows(w,local)).first->second;
        for(const auto& [action,issue]:errors)
            drafts.push_back(Value{Object{{"action",Value{action}},{"layer",Value{layer}},
                {"scope",Value{label}},{"code",Value{issue.code}}}});
        for(auto& [id,row]:local.rows)for(auto& [port,data]:row.links[In].settings){
            // Never partly expand an invalid reference into the destination.
            if(View(data)["touchInput"].p){
                auto resolved=data;
                try {
                    orbit::resolve_surface_references(View(local.metadata)["touchBoard"],resolved,port);
                    data=std::move(resolved);
                } catch(const orbit::Failure& e){
                    if(!errors.contains(id)||errors.at(id).code!=e.issue.code)throw;
                }
            }
            auto note=[&](const string& name){
                refs[name].insert(id);
                scopes[name].insert(label);
                owners_by_port[name].insert(layer);
            };
            note(port);
            if(check_gravity && port=="陀螺仪"){
                const auto ref=View(data)["instanceId"].str();
                const auto settings=ref.empty()?View(data):View(local.instances.at(ref))["common"];
                if(settings["motion"]["mode"].str()=="四元数")
                    without_gravity.insert((label.empty()?"":label+" · ")+w.find(id).title);
            }
            dependencies(local,data,[&](Value& key){note(required(key));});
        }
    };
    auto projection=active_projection(w);
    collect(prior,"","");
    next.rows=prior.rows;
    for(View item:View(original.metadata)["behaviorLayers"].list()){
        const auto id=required(item["id"]),label=required(item["name"]);
        auto& local=branches.emplace(id,layer_profile(projection,item,nullptr)).first->second;
        collect(local,id,label);
        orbit::visit_conditions(item,[&](View gate,const string&){
            if(gate["system"].p)return;
            auto port=required(gate["port"]);
            refs.try_emplace(port);
            scopes[port].insert(label);
            owners_by_port[port].insert(id);
            gates[port].insert(label);
        });
    }
    auto compatible=[&](const string& from,const string& to) {
        auto old=source.resolve(from),replacement=target.resolve(to);
        check(old.type==replacement.type &&
              (old.endpoint=="sensor/imu")== (replacement.endpoint=="sensor/imu") &&
              (old.endpoint=="surface/0")== (replacement.endpoint=="surface/0"),
              "incompatible replacement");
        return replacement.endpoint;
    };
    // The same target can replace different source controls in disjoint
    // layers. Two endpoints may not collapse into one in the same layer.
    std::map<string,Resources> used;
    std::map<string,string> mapped;
    Array missing,review;
    for (auto& [port,actions]:refs) {
        auto choice=cmd["map"][port];
        auto to=choice.p?choice.str():port;
        if (choice.p) check(choice.get<string>(),"invalid device replacement");
        if (!to.empty()) {
            try {
                check(choice.p || !prev.p || same(d,prev) || (!port.starts_with("Hid")&&!port.starts_with("帽")),
                      "raw reference needs confirmation");
                auto& owners=used[compatible(port,to)];
                const auto& locals=owners_by_port.at(port);
                for(const auto& layer:locals)check(!owners.contains(layer),"duplicate replacement");
                owners.insert(locals.begin(),locals.end());
            } catch (const std::invalid_argument& e) {
                Strings alternatives;
                if (!port.starts_with("group-") && !port.starts_with("part-")) {
                    for (View candidate:d["ports"].list()) {
                        auto item=required(candidate);
                        try {
                            compatible(port,item);
                            alternatives.push_back(item);
                        } catch (const std::invalid_argument&) {}
                    }
                }
                missing.push_back(Value{Object{{"port",Value{port}},{"actions",strings(actions)},
                    {"options",strings(alternatives)},{"scopes",strings(scopes[port])},{"gates",strings(gates[port])},
                    {"reason",Value{string(e.what())}}}});
            }
        }
        if(cmd["review"].flag())
            review.push_back(Value{Object{{"port",Value{port}},{"actions",strings(actions)},
                {"scopes",strings(scopes[port])},{"gates",strings(gates[port])}}});
        mapped.emplace(port,to);
    }
    auto request_review=[&]{
        result.pending.push_back(Value{Object{{"kind",Value{string("device")}},{"missing",Value{missing}},
            {"references",Value{review}},{"drafts",Value{drafts}},{"withoutGravity",strings(without_gravity)}}});
    };
    if(!missing.empty())return request_review();
    // Nothing is published until all scopes have a consistent replacement.
    remap(w,prior,next,rejected.at(""),target,mapped);
    for(auto& [id,old]:branches){
        Profile local=old;
        auto& info=object(local.metadata);
        info["controller"]=*d.p;
        info["layout"]=meta.at("layout");
        remap(w,old,local,rejected.at(id),target,mapped);
        commit_rows(next,id,old,local,false);
        auto& layer=editable(next,id);
        auto& obj=object(layer);
        // Prune obsolete addresses in the copy only. A -> B and B -> A
        // use the original templates above and cannot rewrite each other.
        for(auto& [action,row]:object(obj.at("rows"))){
            if(!local.rows.contains(action)||!View(row)["params"].p)continue;
            const auto& was=old.rows.at(action).links[In];
            const auto& now=local.rows.at(action).links[In];
            for(auto& key:was.ports)if(!now.settings.contains(key))
                object(object(row).at("params")).erase("in|"+key);
        }
        auto rewrite_condition=[&](Value& gate){
            if(View(gate)["system"].p)return;
            auto& key=object(gate).at("port");
            auto to=mapped.at(required(key));
            if(!to.empty()){key=Value{to};return;}
            // Never drop an exit or silently broaden an activation rule.
            // A missing gate keeps this layer unavailable until reassigned.
            try{target.resolve(required(key));}catch(const orbit::Failure&){return;}
            check(false,"layer condition requires a replacement");
        };
        if(obj.contains("conditions"))
            for(auto& condition:std::get<Array>(obj.at("conditions").data))rewrite_condition(condition);
        else rewrite_condition(layer);
    }
    if(cmd["review"].flag())return request_review();
    if (library.empty()) {
        library=uuid();
        object(original.metadata)["libraryId"]=Value{library};
        meta["libraryId"]=Value{library};
    }
    w.active=w.profiles.size();
    w.profiles.push_back(std::move(next));
}
}
