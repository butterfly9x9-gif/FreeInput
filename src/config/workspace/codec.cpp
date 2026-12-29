#include "config/workspace/model.h"
#include <random>

namespace mapper::config::workspace {
string uuid() {
    std::random_device source;
    string result="00000000-0000-4000-8000-000000000000";
    const char hex[]="0123456789abcdef";
    for (auto& c:result) if (c=='0') c=hex[source()%16];
    result[19]=hex[8+source()%4];
    return result;
}
Action& Workspace::find(const string& id) {
    for (auto& a:actions) if (a.id==id) return a;
    throw std::invalid_argument("unknown action "+id);
}

namespace {
void check_rows(View v,size_t count) {
    check(v.get<Object>(), "rows required");
    for (const auto& [key,value]:v.object()) {
        size_t i{};
        auto result=std::from_chars(key.data(),key.data()+key.size(),i);
        check(result.ec==std::errc{} && i<count && key==std::to_string(i) &&
              View(value).get<Object>(), "invalid action reference");
    }
}
void load_history(Action& a, size_t index, View h) {
    if (!h.p) return;
    a.recorded=true;
    a.extra=fields(h);
    for (auto side:sides) {
        auto& memory=a.history[side];
        memory.ports=list(h[name(side)]);
        for (auto& port:memory.ports) {
            const auto k=key(index,side,port);
            auto latest=h["settings"][k];
            auto& options=memory.options[port];
            auto add=[&](View params) {
                Value data{fields(params)};
                options.import({data,signature(side,data)});
            };
            add(latest);
            auto prior=h["variants"][name(side)+"|"+port];
            check(!prior.p || prior.get<Array>(), "invalid variants");
            for (View params:prior.list()) add(params);
        }
    }
}
Row load_row(Profile& p, const Action& a, size_t index, View v) {
    Row row;
    row.extra=fields(v);
    row.automatic=Value{fields(v["auto"])};
    row.defer=v["deferOut"].flag();
    for (auto side:sides) {
        auto& link=row.links[side];
        link.cleared=v["cleared"+name(side)].flag();
        link.ports=list(v[name(side)]);
        for (auto& port:link.ports) {
            auto k=key(index,side,port);
            auto it=p.unused.find(k);
            Value data{Object{}};
            if (it!=p.unused.end()) {
                check(View(it->second).get<Object>(), "invalid binding parameters");
                data=std::move(it->second);
                p.unused.erase(it);
            } else if (auto prev=a.history[side].options.find(port);prev!=a.history[side].options.end()) {
                data=restore(p,prev->second.entries().front());
            } else link.implicit.insert(port);
            link.settings.emplace(port,std::move(data));
        }
    }
    return row;
}
Value save_history(const Action& a, size_t index) {
    auto h=a.extra;
    for (auto side:sides) {
        auto& m=a.history[side];
        auto ports=m.ports;
        if(side==Out)std::erase_if(ports,[&](const auto& port){return a.library_outputs.contains(port);});
        h[name(side)]=strings(ports);
        for (auto& port:ports) {
            auto k=key(index,side,port), vk=name(side)+"|"+port;
            const auto& options=m.options.at(port).entries();
            object(h["settings"])[k]=options.front().data;
            Array prior;
            for (size_t i=1;i<options.size();++i) prior.push_back(options[i].data);
            if (!prior.empty()) object(h["variants"])[vk]=Value{std::move(prior)};
            else if (h.contains("variants")) object(h["variants"]).erase(vk);
        }
    }
    // A drag returning to its start must not leave a synthetic history edit.
    if(h.contains("variants")&&object(h.at("variants")).empty())h.erase("variants");
    return Value{std::move(h)};
}
}

Workspace decode(View doc,bool allow_empty_catalog) {
    Workspace w;
    w.extra=fields(doc);
    auto names=doc["names"], ids=doc["actionIds"];
    size_t count=names.list().size();
    check(names.get<Array>() && (count>0 || allow_empty_catalog) && count<=4096 && (!ids.p || ids.list().size()==count),"invalid action list");
    w.active=doc["profile"].integer(-1);
    check(w.active<doc["profiles"].list().size(), "invalid active profile");
    check_rows(doc["history"],count);
    Resources seen;
    for (size_t i=0;i<count;++i) {
        auto& a=w.actions.emplace_back();
        a.id=ids.p?required(ids.at(i)):uuid();
        check(seen.insert(a.id).second,"duplicate action");
        a.title=required(names.at(i));
        auto aliases=doc["aliases"][a.id];
        if (aliases.p) a.aliases=list(aliases);
        load_history(a,i,doc["history"][std::to_string(i)]);
        if(auto saved=doc["libraryOutputs"][a.id];saved.p)for(auto& port:list(saved)){
            auto& out=a.history[Out];
            if(out.options.contains(port))continue;
            a.library_outputs.insert(port);
            out.ports.push_back(port);
            Value settings{Object{}};
            out.options[port].import({settings,signature(Out,settings)});
        }
    }
    seen.clear();
    for (View profile:doc["profiles"].list()) {
        auto& p=w.profiles.emplace_back();
        p.id=profile["profileId"].p?required(profile["profileId"]):uuid();
        check(seen.insert(p.id).second,"duplicate profile");
        p.metadata=Value{fields(profile)};
        for (auto k:{"bindings","operationInstances","params"}) object(p.metadata).erase(k);
        p.instances=fields(profile["operationInstances"]);
        p.unused=fields(profile["params"]);
        check_rows(profile["bindings"],count);
        for (size_t i=0;i<count;++i) {
            auto v=profile["bindings"][std::to_string(i)];
            if (v.p) p.rows.emplace(w.actions[i].id,load_row(p,w.actions[i],i,v));
        }
    }
    for (auto k:{"profiles","names","history","libraryOutputs","actionIds","profile"}) w.extra.erase(k);
    return w;
}

Value encode(const Workspace& w) {
    auto doc=w.extra;
    Array names, ids, profiles;
    Object history;
    for (size_t i=0;i<w.actions.size();++i) {
        auto& a=w.actions[i];
        names.push_back(Value{a.title});
        ids.push_back(Value{a.id});
        if (!a.aliases.empty()) object(doc["aliases"])[a.id]=strings(a.aliases);
        else if (doc.contains("aliases")) object(doc["aliases"]).erase(a.id);
        if(!a.library_outputs.empty())
            object(doc["libraryOutputs"])[a.id]=strings(a.library_outputs);
        if (a.recorded) history.emplace(std::to_string(i),save_history(a,i));
    }
    for (auto& p:w.profiles) {
        auto item=fields(p.metadata);
        item["profileId"]=Value{p.id};
        Object params=p.unused, bindings;
        if (!p.instances.empty()) item["operationInstances"]=Value{p.instances};
        for (size_t i=0;i<w.actions.size();++i) {
            auto it=p.rows.find(w.actions[i].id);
            if (it==p.rows.end()) continue;
            auto& row=it->second;
            auto r=row.extra;
            if (!View(row.automatic).object().empty()) r["auto"]=row.automatic;
            else r.erase("auto");
            if (row.defer) r["deferOut"]=Value{true}; else r.erase("deferOut");
            for (auto side:sides) {
                auto& link=row.links[side];
                r[name(side)]=strings(link.ports);
                if (link.cleared) r["cleared"+name(side)]=Value{true};
                else r.erase("cleared"+name(side));
                for (auto& port:link.ports) if (!link.implicit.contains(port) ||
                        w.actions[i].history[side].options.contains(port))
                    params[key(i,side,port)]=link.settings.at(port);
            }
            bindings.emplace(std::to_string(i),Value{std::move(r)});
        }
        item["bindings"]=Value{std::move(bindings)};
        item["params"]=Value{std::move(params)};
        profiles.push_back(Value{std::move(item)});
    }
    doc["profiles"]=Value{std::move(profiles)};
    doc["profile"]=number(w.active);
    doc["names"]=Value{std::move(names)};
    doc["actionIds"]=Value{std::move(ids)};
    doc["history"]=Value{std::move(history)};
    return Value{std::move(doc)};
}
}
