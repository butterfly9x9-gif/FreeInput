#include "config/workspace/layer_edit.h"
#include "config/orbit/import.h"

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
    if (auto o=std::get_if<Object>(&v.data)) {
        for (auto k : {"camera","expanded","panelOpen","viewport","selected","focus"}) o->erase(k);
        for (auto& [_,x] : *o) canonical(x);
    }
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
    } else if (!settings["repeat"].flag()) p.erase("hz");
}
}
string signature(Side side, View settings) {
    Value copy{fields(settings)};
    auto& p=object(copy);
    p.erase("bindingId");
    effective_fields(side,copy);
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
    if(variant>=0)return saved.at(size_t(variant));
    const auto eligible=saved.preferred(layer_name);
    check(eligible.size()==1,"variant required");
    return saved.at(eligible.front());
}

Preset snapshot(const Profile& profile, Side side, const Value& data) {
    Value copy=data;
    auto& p=object(copy);
    p.erase("bindingId");
    View v(copy);
    if (v["instanceId"].p) {
        const auto ref=required(v["instanceId"]);
        auto it=profile.instances.find(ref);
        check(side==In && it!=profile.instances.end(), "missing instance "+ref);
        Object definition, slots;
        for (auto field:{"kind","endpoint","common"}) {
            auto value=View(it->second)[field];
            if (value.p) definition[field]=*value.p;
        }
        const auto selected=list(v["slotIds"]);
        check(!selected.empty(),"empty slot selection");
        for (auto& slot:selected) {
            auto local=View(it->second)["slots"][slot];
            check(local.get<Object>(), "missing slot "+slot);
            slots.emplace(slot,*local.p);
        }
        definition["slots"]=Value{std::move(slots)};
        p["operationTemplate"]=Value{std::move(definition)};
    }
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
                if(selected&&std::string_view(k)=="common")continue;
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
    Object history,library;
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
        if(auto ports=committed["libraryOutputs"][id];ports.p)library[id]=*ports.p;
    }
    auto& doc=object(draft);
    doc["history"]=Value{std::move(history)};
    if(library.empty())doc.erase("libraryOutputs");
    else doc["libraryOutputs"]=Value{std::move(library)};
}

// Rebuild each confirmed port from its pre-session choices. No edit count,
// journal length or intermediate gesture can change the final preset set.
void confirm_execution(Workspace& w,const orbit::Review& review,Object& basis,bool gravity_blocked){
    auto& p=w.current();
    const auto& graph=review.compilation.graph;
    check(graph.profile==p.id&&!graph.actions.empty(),"no runnable mapping");
    // Rebuild each port ONCE from its pre-session baseline plus every
    // currently admitted branch. Traversing branches in reverse puts the
    // base preset first without allowing it to erase a layer variant.
    std::map<unsigned,Profile> local;
    std::optional<Value> document;
    Resources prepared;
    for(auto it=graph.actions.rbegin();it!=graph.actions.rend();++it){
        const auto& accepted=*it;
        const auto* profile=&p;
        const auto* admitted=&review.input_ports;
        if(accepted.layer){
            const auto& layer=graph.layers.at(accepted.layer-1);
            if(!has(layer.overrides,accepted.id))continue;
            if(!local.contains(accepted.layer)){
                if(!document)document=active_projection(w);
                local.emplace(accepted.layer,layer_profile(*document,find_layer(p,layer.id),p.connected));
            }
            profile=&local.at(accepted.layer);
            admitted=&review.layer_ports.at(layer.id);
        }
        auto& action=w.find(accepted.id);
        const auto& row=profile->rows.at(action.id);
        Strings inputs;
        for(auto& input:admitted->at(action.id))
            if(!gravity_blocked||!input.needs_gravity)inputs.push_back(input.name);
        if(inputs.empty())continue;
        for(auto side:sides){
            const auto& link=row.links[side];
            auto& memory=action.history[side];
            for(const auto& port:side==In?inputs:link.ports){
                auto key=json::write(strings(Strings{action.id,name(side),port}));
                if(side==Out&&action.library_outputs.erase(port))memory.options.erase(port);
                auto& options=memory.options[port];
                if(prepared.insert(key).second){
                    auto [entry,first]=basis.try_emplace(key,Value{Array{}});
                    if(first){
                        auto& saved=std::get<Array>(entry->second.data);
                        for(const auto& old:options.entries())
                            saved.push_back(Value{Object{{"preset",old.value.data},{"origins",strings(old.origins)}}});
                    }else if(!options.empty()){
                        options={};
                        for(View old:View(entry->second).list()){
                            auto value=old["origins"].p&&old["preset"].p?old["preset"]:old;
                            options.import({*value.p,signature(side,value)},read_origins(old["origins"]));
                        }
                    }else{
                        // A suggestion explicitly forgotten during this run
                        // must not be reintroduced by another branch.
                        memory.options.erase(port);
                        continue;
                    }
                }else if(!has(memory.ports,port)){
                    memory.options.erase(port);
                    continue;
                }
                if(!has(memory.ports,port))memory.ports.push_back(port);
                options.remember(snapshot(*profile,side,link.settings.at(port)),profile->layer_name);
                action.recorded=true;
            }
        }
    }
}
}
