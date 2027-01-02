#include <algorithm>
#include <tuple>
#include "config/workspace/projection.h"
#include "config/workspace/layer_edit.h"
#include "config/orbit/readers.h"

namespace mapper::config::workspace {
namespace {
// Canonicalize decimal text without double rounding. Keep the original values
// in the payload for restoration and only compare the normalized signature.
string decimal(string text) {
    const bool negative = text.starts_with('-');
    if (negative) text.erase(0,1);
    auto pos = text.find_first_of("eE");
    int exponent = 0;
    if (pos != string::npos) {
        exponent = std::stoi(text.substr(pos+1));
        check(exponent >= -10000 && exponent <= 10000, "number exponent");
        text.resize(pos);
    }
    pos = text.find('.');
    if (pos != string::npos) {
        exponent -= int(text.size()-pos-1);
        text.erase(pos,1);
    }
    text.erase(0,text.find_first_not_of('0'));
    if (text.empty()) return "0";
    while (text.back()=='0') { text.pop_back(); ++exponent; }
    return (negative ? "-" : "") + text + "e" + std::to_string(exponent);
}
void canonical(Value& v) {
    if (auto n=std::get_if<json::Number>(&v.data)) n->text=decimal(n->text);
    if (auto a=std::get_if<Array>(&v.data)) for(auto& x:*a) canonical(x);
    if (auto o=std::get_if<Object>(&v.data)) for (auto& [_,x] : *o) canonical(x);
}
void effective_fields(Side side,Value& copy){
    auto& p=object(copy);
    View settings(copy);
    // Old editors copied these literal defaults onto unrelated ports.
    // Compare their absence as equivalent without manufacturing parameters.
    auto omit_default=[&](const char* key,int value){
        if(auto n=settings[key].get<json::Number>();n&&decimal(n->text)==decimal(std::to_string(value)))
            p.erase(key);
    };
    omit_default("threshold",20);
    omit_default("gain",100);
    if(settings["trigger"].str()=="按下")p.erase("trigger");
    omit_default("hold",400);
    if (side==In) {
        auto gesture=settings["trigger"].str();
        if (!settings["exclusive"].flag()) p.erase("exclusive");
        if (gesture!="长按") p.erase("hold");
        if (gesture!="双击") p.erase("doubleMs");
        if (gesture!="松开") p.erase("releaseMs");
        if (gesture!="组合键") for (auto k:{"members","order","any","chordMs"}) p.erase(k);
    } else {
        if (!settings["repeat"].flag()){p.erase("hz");p.erase("repeat");}
        if (!settings["latch"].flag())p.erase("latch");
    }
}
}
string signature(Side side, View settings) {
    Value copy{fields(settings)};
    auto& p=object(copy);
    if(side==In)orbit::strip_binding_bias(p);
    p.erase("bindingId");
    effective_fields(side,copy);
    omit_editor_view(p);
    // Shared operations store the same gesture parameters one level deeper.
    // Compare only the selected slots, never another gesture's dormant times.
    View definition=View(copy)["operationTemplate"];
    if(side==In&&definition["kind"].str()=="gestures"&&definition["slots"].get<Object>()){
        auto& slots=object(object(p.at("operationTemplate")).at("slots"));
        for(auto& [_,slot]:slots)effective_fields(In,slot);
    }
    canonical(copy);
    return json::write(copy);
}

policy::Origins read_origins(View sources) {
    policy::Origins result;
    check(!sources.p||sources.get<Array>(),"invalid preset origins");
    for(View origin:sources.list()){
        check(origin.get<string>(),"invalid preset origin");
        result.insert(origin.str().empty()?string{}:required(origin));
    }
    return result;
}

const Preset& recall(const Options& saved,const string& layer_name,int variant) {
    const auto eligible=saved.local(layer_name);
    if(variant>=0){
        check(std::ranges::find(eligible,size_t(variant))!=eligible.end(),"variant belongs to another layer");
        return saved.at(size_t(variant));
    }
    check(eligible.size()==1,"variant required");
    return saved.at(eligible.front());
}

Preset snapshot(const Profile& profile, Side side, const Value& data) {
    View instance;
    if(auto ref=View(data)["instanceId"];ref.p){
        auto it=profile.instances.find(required(ref));
        check(side==In&&it!=profile.instances.end(),"missing instance "+ref.str());
        instance=it->second;
    }
    auto copy=orbit::port_settings(data,instance);
    if(side==In)orbit::strip_binding_bias(object(copy));
    return {copy,signature(side,copy)};
}

Value restore(Profile& profile, const Preset& preset, Restore mode) {
    auto p=fields(preset.data);
    View v(preset.data);
    if (v["instanceId"].p) {
        auto ref=required(v["instanceId"]);
        auto definition=v["operationTemplate"];
        auto it=profile.instances.find(ref);
        auto slots=list(v["slotIds"]);
        check(!slots.empty(), "missing slot");
        if (it==profile.instances.end()) {
            check(definition.get<Object>() && definition["slots"].get<Object>() &&
                  definition["slots"].object().size()==slots.size(),"missing operation template");
            it=profile.instances.emplace(ref,*definition.p).first;
        }
        auto& item=it->second;
        // Explicit recall selects local slots, never a new value for an
        // already running sibling. Automatic completion remains strict.
        const bool selected=mode==Restore::Selected && definition.p;
        Resources owned;
        if(selected){
            for(const auto& [_,row]:profile.rows)for(const auto& [port,binding]:row.links[In].settings){
                View data(binding);
                if(data["instanceId"].str()==ref)
                    for(auto& id:list(data["slotIds"]))owned.insert(id);
            }
        }
        if (definition.p) {
            for (auto k:{"kind","endpoint","common"}) {
                if(std::string_view(k)=="common"&&(selected||orbit::same_settings(View(item)[k],definition[k])))continue;
                auto a=View(item)[k], b=definition[k];
                check((!a.p&&!b.p)||(a.p&&b.p&&json::write(*a.p)==json::write(*b.p)),
                      "shared setting conflict "+ref+"."+k);
            }
        }
        if(selected&&owned.empty())object(item)["common"]=Value{fields(definition["common"])};
        auto& target=object(object(item)["slots"]);
        for (auto& slot:slots) {
            auto from=definition["slots"][slot];
            if (!target.contains(slot)||(selected&&!owned.contains(slot))) {
                check(from.get<Object>(), "missing slot "+slot);
                target.insert_or_assign(slot,*from.p);
            } else if (from.p) check(json::write(*from.p)==json::write(target.at(slot)),
                                    "slot setting conflict "+ref+"."+slot);
        }
        p.erase("operationTemplate");
    }
    return Value{std::move(p)};
}

// A draft may reorder or remove actions. Only the catalog owns previous
// successes. Never import a client's projected presets back from a slider edit.
void retain_history(Value& draft, View committed){
    const auto ids=list(View(draft)["actionIds"]);
    std::map<string,string> indices;
    for(size_t i=0;i<ids.size();++i)indices[ids[i]]=std::to_string(i);
    Object history,library,suggestions;
    size_t i=0;
    for(auto& id:list(committed["actionIds"])){
        auto old=std::to_string(i++);
        if(!indices.contains(id))continue;
        auto& index=indices.at(id);
        if(auto prior=committed["history"][old];prior.p){
            auto entry=fields(prior);
            if(old!=index&&entry.contains("settings"))
                reindex(object(entry.at("settings")),{{old,index}});
            history[index]=Value{std::move(entry)};
        }
        if(auto scoped=committed["layerSuggestions"][id];scoped.p)suggestions[id]=*scoped.p;
        if(auto ports=committed["libraryOutputs"][id];ports.p)library[id]=*ports.p;
    }
    auto& doc=object(draft);
    doc["history"]=Value{std::move(history)};
    if(suggestions.empty())doc.erase("layerSuggestions");
    else doc["layerSuggestions"]=Value{std::move(suggestions)};
    if(library.empty())doc.erase("libraryOutputs");
    else doc["libraryOutputs"]=Value{std::move(library)};
}

// Learn only ports admitted by the same compiled graph that actually ran.
void confirm_execution(Workspace& w,const orbit::Review& review,Object& basis,bool gravity_blocked){
    auto& p=w.current();
    const auto& graph=review.compilation.graph;
    using Batch=std::vector<std::pair<string,Preset>>;
    using Identity=std::tuple<string,Side,string>;
    std::map<Identity,Batch> admitted_ports;
    std::vector<Identity> port_order;
    check(graph.profile==p.id&&!graph.actions.empty(),"no runnable mapping");
    // The same port may be active in several layers. Each branch replaces
    // only what it contributed in this session; peers and prior runs survive.
    for(auto it=graph.actions.rbegin();it!=graph.actions.rend();++it){
        const auto& accepted=*it;
        string origin;
        const auto* admitted=&review.admitted;
        if(accepted.layer){
            const auto& layer=graph.layers.at(accepted.layer-1);
            origin=library_key(find_layer(p,layer.id));
            admitted=&review.layer_ports.at(layer.id);
        }
        const auto& ports=admitted->at(accepted.id);
        if(ports.implicit)continue;
        auto& action=w.find(accepted.id);
        auto usable=[&](const auto& input){return !gravity_blocked||!input.needs_gravity;};
        if(std::none_of(ports.inputs.begin(),ports.inputs.end(),usable))continue;
        for(auto side:sides){
            for(const auto& entry:side==In?ports.inputs:ports.outputs){
                if(!usable(entry))continue;
                Value settings=entry.settings;
                if(side==In)orbit::strip_binding_bias(object(settings));
                omit_editor_view(object(settings));
                auto [slot,first]=admitted_ports.try_emplace(Identity{action.id,side,entry.name});
                if(first)port_order.push_back(slot->first);
                slot->second.emplace_back(origin,Preset{settings,signature(side,settings)});
            }
        }
    }
    // Preserve the control order in the player's mapping (e.g. LT before LB).
    for(const auto& identity:port_order){
        auto& batch=admitted_ports.at(identity);
        const auto& [id,side,port]=identity;
        auto& action=w.find(id);
        auto& memory=action.history[side];
        auto& options=memory.options[port];
        Resources active;
        for(auto& [origin,_]:batch){
            auto key=json::write(strings(Strings{id,name(side),port,origin}));
            bool first=basis.emplace(key,Value{true}).second;
            // Once forgotten, do not resurrect this origin just because a
            // second layer is still running on the same port.
            if(!first&&!options.available(origin))continue;
            if(side==Out&&action.suggestions[origin].erase(port))options.forget(origin);
            active.insert(origin);
        }
        if(active.empty()){
            if(options.empty())memory.options.erase(port);
            continue;
        }
        auto key=json::write(strings(Strings{id,name(side),port}));
        auto [baseline,first]=basis.try_emplace(key,Value{Array{}});
        if(first){
            auto& saved=std::get<Array>(baseline->second.data);
            for(const auto& old:options.entries()){
                auto origins=old.origins;
                if(side==Out)for(auto& [scope,ports]:action.suggestions)if(ports.contains(port))origins.erase(scope);
                if(!origins.empty()||old.origins.empty())
                    saved.push_back(Value{Object{{"preset",old.value.data},{"origins",strings(origins)}}});
            }
        }else{
            // Rebuild the saved order exactly, even after scrubbing a knob
            // through other known variants. Retain inactive layers verbatim.
            Options restored;
            for(View old:View(baseline->second).list()){
                auto origins=read_origins(old["origins"]);
                if(origins.empty()&&!active.contains(""))continue;
                if(!origins.empty()){
                    std::erase_if(origins,[&](const string& s){return !active.contains(s);});
                    if(origins.empty())continue;
                }
                Value value=*old["preset"].p;
                if(side==In)orbit::strip_binding_bias(object(value));
                restored.import({value,signature(side,value)},std::move(origins));
            }
            for(auto& origin:active)options.forget(origin);
            for(auto& old:options.entries())restored.import(old.value,old.origins);
            options=std::move(restored);
        }
        if(!has(memory.ports,port))memory.ports.push_back(port);
        for(auto& [origin,preset]:batch)if(active.contains(origin))
            options.remember(std::move(preset),origin);
        action.recorded=true;
    }
}
}
