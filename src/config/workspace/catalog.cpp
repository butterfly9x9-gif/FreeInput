#include "config/workspace/layer_edit.h"

namespace mapper::config::workspace {
Action& numbered_action(Workspace& w){
    Resources taken;
    for(const auto& a:w.actions){
        taken.insert(normalize(a.title));
        for(auto& alias:a.aliases)taken.insert(normalize(alias));
    }
    size_t n=1;
    auto next=[&]{return "新行为 "+std::to_string(n);};
    while(taken.contains(normalize(next())))++n;
    auto& a=w.actions.emplace_back();
    a.id=uuid();a.title=next();
    return a;
}
// Only the legacy adapter uses ordinal parameter addresses. Unknown extension
// fields remain untouched. The editing model itself is keyed by action ID.
void reindex(Object& params,const std::map<string,string>& indices) {
    Object next;
    for (auto& [key,data]:params) {
        auto end=key.find('|');
        auto first=key.substr(0,end);
        string destination=key;
        if (end!=string::npos && indices.contains(first)) {
            auto& index=indices.at(first);
            if (index.empty()) continue;
            destination=index+key.substr(end);
        }
        check(next.emplace(destination,std::move(data)).second,"parameter collision");
    }
    params=std::move(next);
}
namespace {
void forget(Workspace& w,View cmd) {
    auto& a=w.find(required(cmd["action"]));
    auto port=required(cmd["port"]);
    auto direction=required(cmd["side"]);
    check(direction=="in"||direction=="out","invalid side");
    auto& m=a.history[direction=="in"?In:Out];
    const auto layer=cmd["layer"].str();
    const string key=layer.empty()?string{}:library_key(find_layer(w.current(),layer));
    check(m.offers(port,key),"unknown historical port");
    m.options.at(port).forget(key);
    if(m.options.at(port).empty()){
        m.options.erase(port);
        std::erase(m.ports,port);
    }
    if(direction=="out")a.suggestions[key].erase(port);
    for (auto& profile:w.profiles) {
        auto it=profile.rows.find(a.id);
        if (key.empty()&&it!=profile.rows.end() && View(it->second.automatic)[direction].str()==port)
            it->second.automatic=Value{Object{}};
        // A forgotten suggestion becomes an ordinary binding everywhere.
        // The next allocation must not retract an already configured port.
        auto& meta=object(profile.metadata);
        if(meta.contains("behaviorLayers")){
            for(auto& layer:std::get<Array>(meta.at("behaviorLayers").data)){
                if(library_key(layer)==key&&View(layer)["rows"][a.id]["auto"][direction].str()==port)
                    object(object(object(layer).at("rows")).at(a.id)).erase("auto");
            }
        }
    }
    if (a.extra.contains("settings")) {
        auto i=size_t(&a-w.actions.data());
        object(a.extra["settings"]).erase(std::to_string(i)+"|"+direction+"|"+port);
    }
    if (a.extra.contains("variants")) object(a.extra["variants"]).erase(direction+"|"+port);
}
}
void catalog_command(Workspace& w,View cmd) {
    if (cmd["op"].str()=="forget") return forget(w,cmd);
    Strings order;
    if (cmd["op"].str()=="reorder") {
        order=list(cmd["order"]);
        check(order.size()==w.actions.size(),"missing action in order");
    } else {
        auto id=required(cmd["action"]);
        w.find(id);
        check(w.actions.size()>1,"last action");
        for (auto& a:w.actions) if (a.id!=id) order.push_back(a.id);
        if (w.extra.contains("aliases")) object(w.extra["aliases"]).erase(id);
        for (auto& p:w.profiles) {
            p.rows.erase(id);
            auto& meta=object(p.metadata);
            if(meta.contains("behaviorLayers"))
                for(auto& layer:std::get<Array>(meta.at("behaviorLayers").data))
                    object(object(layer).at("rows")).erase(id);
            if (meta.contains("gameNames")) object(meta["gameNames"]).erase(id);
            if (meta.contains("gameWords")) std::erase_if(object(meta["gameWords"]),
                [&](const auto& pair){return View(pair.second).str()==id;});
        }
    }
    std::map<string,string> indices;
    for (size_t i=0;i<w.actions.size();++i) indices[std::to_string(i)]="";
    std::vector<Action> actions;
    for (const auto& id:order) {
        auto& a=w.find(id);
        indices.at(std::to_string(&a-w.actions.data()))=std::to_string(actions.size());
        actions.push_back(a);
    }
    for (auto& a:actions) if (a.extra.contains("settings")) reindex(object(a.extra["settings"]),indices);
    for (auto& p:w.profiles) reindex(p.unused,indices);
    w.actions=std::move(actions);
}
}
