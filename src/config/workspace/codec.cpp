#include "config/workspace/model.h"
#include "config/orbit/parameters.h"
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
    // Rebuild this sidecar in canonical preset order, including after a
    // deletion or a merge of two effectively identical settings.
    a.extra.erase("layerSources");
    for (auto side:sides) {
        auto& memory=a.history[side];
        memory.ports=list(h[name(side)]);
        for (auto& port:memory.ports) {
            const auto k=key(index,side,port);
            auto latest=h["settings"][k];
            auto& options=memory.options[port];
            auto sources=h["layerSources"][name(side)+"|"+port];
            size_t ordinal=0;
            auto add=[&](View params) {
                Value data{fields(params)};
                if(side==In)orbit::strip_binding_bias(object(data));
                options.import({data,signature(side,data)},read_origins(sources.at(ordinal++)));
            };
            add(latest);
            auto prior=h["variants"][name(side)+"|"+port];
            check(!prior.p || prior.get<Array>(), "invalid variants");
            for (View params:prior.list()) add(params);
        }
    }
}
Row load_row(Profile& p, size_t index, View v) {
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
            } else {
                // Loading a bound port never requests a historical variant.
                link.implicit.insert(port);
            }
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
        Strings confirmed;
        for (auto& port:ports) {
            auto k=key(index,side,port), vk=name(side)+"|"+port;
            auto saved=m.options.at(port);
            if(side==Out)for(auto& [key,items]:a.suggestions)if(items.contains(port))saved.forget(key);
            if(saved.empty())continue;
            confirmed.push_back(port);
            const auto& options=saved.entries();
            object(h["settings"])[k]=options.front().value.data;
            Array prior,sources;
            bool attributed=false;
            for (size_t i=0;i<options.size();++i) {
                if(i)prior.push_back(options[i].value.data);
                attributed|=!options[i].origins.empty();
                sources.push_back(strings(options[i].origins));
            }
            if(attributed)object(h["layerSources"])[vk]=Value{std::move(sources)};
            if (!prior.empty()) object(h["variants"])[vk]=Value{std::move(prior)};
            else if (h.contains("variants")) object(h["variants"]).erase(vk);
        }
        h[name(side)]=strings(confirmed);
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
        auto suggest=[&](string key,View saved){
            if(!saved.p)return;
            for(auto& port:list(saved)){
                auto& out=a.history[Out];
                if(out.offers(port,key))continue;
                a.suggestions[key].insert(port);
                if(!out.options.contains(port))out.ports.push_back(port);
                Value settings{Object{}};
                out.options[port].import({settings,signature(Out,settings)},{key});
            }
        };
        suggest("",doc["libraryOutputs"][a.id]);
        for(auto& [key,saved]:doc["layerSuggestions"][a.id].object())suggest(key,saved);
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
            if (v.p) p.rows.emplace(w.actions[i].id,load_row(p,i,v));
        }
    }
    for (auto k:{"profiles","names","history","libraryOutputs","layerSuggestions","actionIds","profile"}) w.extra.erase(k);
    return w;
}

namespace {
Value encode_profile(const Workspace& w,const Profile& p) {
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
    return Value{std::move(item)};
}
}

// Projection needs neither unrelated profiles nor a copy of the history.
Value active_projection(const Workspace& w) {
    Array names,ids;
    for(const auto& a:w.actions){
        names.push_back(Value{a.title});
        ids.push_back(Value{a.id});
    }
    auto p=encode_profile(w,w.profiles.at(w.active));
    object(p).erase("behaviorLayers");
    return Value{Object{{"names",Value{std::move(names)}},{"actionIds",Value{std::move(ids)}},
        {"profile",number(0)},{"profiles",Value{Array{std::move(p)}}}}};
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
        for(auto& [key,ports]:a.suggestions)if(!ports.empty()){
            if(key.empty())object(doc["libraryOutputs"])[a.id]=strings(ports);
            else object(object(doc["layerSuggestions"])[a.id])[key]=strings(ports);
        }
        if (a.recorded) history.emplace(std::to_string(i),save_history(a,i));
    }
    for (auto& p:w.profiles) profiles.push_back(encode_profile(w,p));
    doc["profiles"]=Value{std::move(profiles)};
    doc["profile"]=number(w.active);
    doc["names"]=Value{std::move(names)};
    doc["actionIds"]=Value{std::move(ids)};
    doc["history"]=Value{std::move(history)};
    return Value{std::move(doc)};
}
}
