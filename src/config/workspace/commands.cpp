#include "config/workspace/migration.h"
#include "config/workspace/surface_recall.h"
#include "config/orbit/readers.h"
#include "config/orbit/parameters.h"

namespace mapper::config::workspace {
namespace {
void edit_instance(Workspace& w,View cmd,Result& report) {
    auto& p=w.current();
    auto ref=required(cmd["instance"]);
    auto& definition=p.instances.at(ref);
    auto slot=cmd["slot"].str();
    auto& target=slot.empty()?object(definition)["common"]:object(object(definition).at("slots")).at(slot);
    target=Value{fields(cmd["settings"])};
    if(slot.empty())orbit::strip_device_bias(object(target));
    for (auto& a:w.actions) if (p.rows.contains(a.id)) {
        auto& row=p.rows.at(a.id);
        for (auto& [port,data]:row.links[In].settings) {
            View v(data);
            if (v["instanceId"].str()!=ref || (!slot.empty() && !has(list(v["slotIds"]),slot))) continue;
            check_setting(p,a,In,port,data);
            if(View(row.automatic)["in"].p)row.automatic=Value{Object{}};
            report.affected.push_back(Value{a.id});
        }
    }
}
}
void attach(Workspace& w,Action& a,Side side,const string& port,const Value& data) {
    auto& p=w.current();
    auto& row=p.rows[a.id];
    auto& b=row.links[side];
    Value saved=data;
    if(side==In)orbit::strip_binding_bias(object(saved));
    if (View(saved)["operationTemplate"].p) saved=restore(p,{saved,{}},Restore::Selected);
    if(side==In)orbit::resolve_surface_references(View(p.metadata)["touchBoard"],saved,port);
    else upgrade_output(port,saved);
    if (!has(b.ports,port)) b.ports.push_back(port);
    else if (auto id=View(b.settings.at(port))["bindingId"]; id.p) {
        check(!View(saved)["bindingId"].p || View(saved)["bindingId"].str()==id.str(),
              "cannot change binding identity");
        object(saved)["bindingId"]=*id.p;
    }
    b.settings[port]=saved;
    b.implicit.erase(port);
    b.cleared=false;
    row.defer=false;
    if (View(row.automatic)[name(side)].p) row.automatic=Value{Object{}};
}
void command(Workspace& w,View cmd,Result& result) {
    auto op=required(cmd["op"]);
    if (op=="delete" || op=="reorder" || op=="forget") return catalog_command(w,cmd);
    if (op=="quick") return quick(w,cmd,result);
    if (op=="table") return table(w,cmd,result);
    if (op=="importProfile") return import_profile(w,cmd["file"]);
    if (op=="renameProfile") return rename_profile(w,cmd);
    if (op=="deleteProfile") return delete_profile(w,cmd);
    if (op=="device") return device(w,cmd,result);
    if (op=="instance") return edit_instance(w,cmd,result);
    if (op=="rename" || op=="create") return rename_action(w,cmd);
    if (op=="select") {
        auto id=required(cmd["profile"]);
        for (size_t i=0;i<w.profiles.size();++i) if (w.profiles[i].id==id) { w.active=i; return; }
        throw std::invalid_argument("unknown profile");
    }
    if (op=="define") {
        auto ref=required(cmd["instance"]);
        auto definition=cmd["definition"];
        check(definition["slots"].get<Object>() && definition["kind"].p && definition["endpoint"].p &&
              w.current().instances.emplace(ref,*definition.p).second, "invalid or duplicate instance");
        if(definition["common"].get<Object>())
            orbit::strip_device_bias(object(object(w.current().instances.at(ref)).at("common")));
        return;
    }
    auto& a=w.find(required(cmd["action"]));
    auto& p=w.current();
    auto sideName=required(cmd["side"]);
    check(sideName=="in" || sideName=="out","invalid side");
    Side side=sideName=="in"?In:Out;
    auto& row=p.rows[a.id];
    auto& b=row.links[side];
    auto port=cmd["port"].str();
    if (op=="clear" || op=="resume") {
        if (op=="clear") {
            if (port.empty()) { b.ports.clear(); b.settings.clear(); b.implicit.clear(); }
            else { check(b.settings.erase(port)>0,"unknown binding"); std::erase(b.ports,port); b.implicit.erase(port); }
            if (View(row.automatic)[sideName].p) row.automatic=Value{Object{}};
        }
        b.cleared=op=="clear" && b.ports.empty();
        if (side==Out) row.defer=false;
        return;
    }
    check(op=="bind","unknown command "+op);
    port=required(cmd["port"]);
    Value data{fields(cmd["settings"])};
    bool recalled=cmd["preset"].flag();
    if (cmd["variant"].p) {
        recalled=true;
        check(!cmd["settings"].p,"ambiguous settings");
        check(cmd["variant"].integer(-1)>=0,"invalid variant");
        data=recall(a.history[side].options.at(port),p.layer_name,cmd["variant"].integer()).data;
    } else if (!cmd["settings"].p) {
        if (b.settings.contains(port)) data=b.settings.at(port);
        else if (a.history[side].offers(port,p.layer_name)) {
            recalled=true;
            data=recall(a.history[side].options.at(port),p.layer_name).data;
        }
    }
    if(recalled&&side==In&&!View(data)["touchInput"].list().empty()&&!View(data)["passTouch"].flag()){
        auto plan=recall_surface(p,a.id,port,data);
        if(!plan.affected.empty()&&!cmd["keepCommon"].flag()){
            Value option{Object{{"port",Value{port}},{"settings",data},{"keepCommon",Value{true}},
                                {"affected",strings(plan.affected)}}};
            result.pending.push_back(Value{Object{{"action",Value{a.id}},{"side",Value{sideName}},
                {"kind",Value{string("review")}},{"options",Value{Array{std::move(option)}}},{"rivals",Value{Array{}}}}});
            return;
        }
        object(p.metadata)["touchBoard"]=std::move(plan.board);
    }
    attach(w,a,side,port,data);
    Row manual=row;
    if (View(row.automatic)[name(opposite(side))].p) manual.links[opposite(side)]={};
    check_binding(p,a,manual);
    result.affected.push_back(Value{a.id});
}
}
