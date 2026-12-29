#include "config/workspace/model.h"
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
    Profile next=original;
    next.connected=nullptr;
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
    std::map<string,Resources> refs;
    for (auto& [id,row]:next.rows) for (auto& [port,data]:row.links[In].settings) {
        orbit::resolve_surface_references(source.layout.surface,data,port);
        refs[port].insert(id);
        dependencies(next,data,[&](Value& key) { refs[required(key)].insert(id); });
    }
    auto compatible=[&](const string& from,const string& to) {
        auto old=source.resolve(from),replacement=target.resolve(to);
        check(old.type==replacement.type &&
              (old.endpoint=="sensor/imu")== (replacement.endpoint=="sensor/imu") &&
              (old.endpoint=="surface/0")== (replacement.endpoint=="surface/0"),
              "incompatible replacement");
        return replacement.endpoint;
    };
    Resources used;
    std::map<string,string> mapped;
    Array missing;
    for (auto& [port,actions]:refs) {
        auto choice=cmd["map"][port];
        auto to=choice.p?choice.str():port;
        if (choice.p) check(choice.get<string>(),"invalid device replacement");
        if (!to.empty()) {
            try {
                check(choice.p || !prev.p || same(d,prev) || (!port.starts_with("Hid")&&!port.starts_with("帽")),
                      "raw reference needs confirmation");
                check(used.insert(compatible(port,to)).second,"duplicate replacement");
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
                    {"options",strings(alternatives)},
                    {"reason",Value{string(e.what())}}}});
            }
        }
        mapped.emplace(port,to);
    }
    if (!missing.empty()) {
        result.pending.push_back(Value{Object{{"kind",Value{string("device")}},{"missing",Value{missing}}}});
        return;
    }
    // Reject/remove first using the original references. Rewrite shared
    // definitions once so A<->B swaps are safe across multiple actions.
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
    for(auto& [id,row]:next.rows)check_binding(next,w.find(id),row,BindingCheck::DeviceCopy);
    if (library.empty()) {
        library=uuid();
        object(original.metadata)["libraryId"]=Value{library};
        meta["libraryId"]=Value{library};
    }
    w.active=w.profiles.size();
    w.profiles.push_back(std::move(next));
}
}
