#include "config/workspace/model.h"
#include "config/workspace/surface_recall.h"
#include "config/orbit/readers.h"
#include "config/orbit/parameters.h"

namespace mapper::config::workspace {
namespace {
namespace plan=core::planning;
using policy::Status;
using orbit::identity;

// Physical resources and parameter owners are different identities. A second
// duration does not create another long-press slot. A chord includes its keys.
string resource(const plan::Input& input) {
    const auto& owner=*input.processor;
    auto key=owner.endpoint;
    if(owner.channel.touch)return identity({key,owner.owner,input.slot});
    switch (owner.operation) {
    case plan::Operation::Gestures: {
        auto members=input.members;
        std::sort(members.begin(),members.end());
        return identity({key,"gesture",std::to_string(int(input.rule.gesture)),json::write(strings(members))});
    }
    case plan::Operation::Ranges:
        return identity({key,"band",std::to_string(input.rule.lower),std::to_string(input.rule.upper)});
    case plan::Operation::Posture: return identity({key,"pose",input.slot});
    case plan::Operation::Sectors:
        if (input.region) {
            auto& r=*input.region;
            return identity({key,"region",std::to_string(r.lo),std::to_string(r.hi),
                             std::to_string(r.start),std::to_string(r.width)});
        }
        return identity({key,"region","0.000000","100.000000","0.000000","360.000000"});
    case plan::Operation::Direct: return key;
    }
    throw std::invalid_argument("unknown operation");
}
Resources read(const orbit::Catalog& catalog, const Profile& profile, Side side, const string& port,
               const Value& data, plan::Action& action, orbit::SensorCheck sensors=orbit::SensorCheck::Required) {
    std::vector<plan::Issue> notes;
    auto id=View(data)["bindingId"].str(identity({action.id,name(side),port}));
    if (side==Out) {
        auto& target=action.outputs.emplace_back(orbit::output(port,data,id,notes));
        return {target.resources.begin(),target.resources.end()};
    }
    Value instances{profile.instances};
    orbit::Inputs input{catalog,instances,{}};
    input.sensors=sensors;
    auto offset=action.inputs.size();
    input.read(action,port,data,id,notes);
    Resources result;
    for (size_t i=offset;i<action.inputs.size();++i) result.insert(resource(action.inputs[i]));
    return result;
}
void valid(plan::Action action) {
    if (action.inputs.empty() || action.outputs.empty()) return;
    auto compiled=plan::compile("candidate",{std::move(action)});
    if (!compiled.rejected.empty()) {
        const auto& issue=compiled.rejected.begin()->second;
        throw orbit::Failure(issue.code,issue.field,issue.detail);
    }
}
struct Candidate {
    string port;
    Preset preset;
    Resources resources;
    policy::Origins origins;
    bool restore_board{};
};
using Pool=std::map<string,std::vector<Candidate>>;
struct Prior {
    string port;
    Preset settings;
    Strings choices;
};
using Frozen=std::map<string,Prior>;

void notice(Result& result,const string& action,Side side,const string& port,const string& reason) {
    result.notices.push_back(Value{Object{{"action",Value{action}},{"side",Value{name(side)}},
        {"port",Value{port}},{"reason",Value{reason}}}});
}
void pending(Result& result,const string& action,Side side,const string& kind,Array options,
             const Resources& rivals={}) {
    result.pending.push_back(Value{Object{{"action",Value{action}},{"side",Value{name(side)}},
        {"kind",Value{kind}},{"options",Value{std::move(options)}},{"rivals",strings(rivals)}}});
}
Value describe(const string& port,const Preset& preset,const policy::Origins& origins) {
    Object item{{"port",Value{port}},{"settings",preset.data}};
    if(!origins.empty())item["layerSources"]=strings(origins);
    return Value{std::move(item)};
}

// A prior automatic selection must participate in the next solve. Keep its
// private settings if a different profile has since changed the library.
void release(Profile& p, Row& row, const Action& a, Side side, Frozen& saved) {
    auto marker=View(row.automatic);
    auto port=marker[name(side)].str();
    if (port.empty()) return;
    auto& b=row.links[side];
    auto& m=a.history[side];
    if (b.ports==Strings{port}) {
        auto preset=snapshot(p,side,b.settings.at(port));
        if(side==In&&View(preset.data)["touchInput"].p){
            // Moving the shared control after auto-fill is a manual edit.
            // An invalidated reference still needs the normal re-solve.
            try{
                orbit::resolve_surface_references(View(p.metadata)["touchBoard"],preset.data,port);
                preset.effective=signature(side,preset.data);
            }catch(const orbit::Failure&){}
        }
        const auto& old=marker["settings"];
        bool automatic=old.p ? signature(side,old)==preset.effective :
            (m.options.contains(port) && m.options.at(port).contains(preset));
        if (automatic) {
            auto choices=marker["choices"].p ? list(marker["choices"]) : m.local_ports(p.layer_name);
            saved.emplace(a.id,Prior{port,preset,std::move(choices)});
            b.settings.clear();
            b.implicit.clear();
            b.ports.clear();
        }
    }
    row.automatic=Value{Object{}};
}
void collect(Workspace& w,const orbit::Catalog& catalog,Side side,const Frozen& saved,
             Pool& pool,Resources& taken, Result& result,const Resources& seeds) {
    auto& p=w.current();
    for (const auto& a:w.actions) {
        auto it=p.rows.find(a.id);
        if (it==p.rows.end()) continue;
        auto& row=it->second;
        auto& live=row.links[side];
        for (auto& port:live.ports) {
            try {
                plan::Action action{a.id};
                auto resources=read(catalog,p,side,port,live.settings.at(port),action);
                taken.insert(resources.begin(),resources.end());
            } catch (const std::invalid_argument& e) { notice(result,a.id,side,port,e.what()); }
        }
        auto& other=row.links[opposite(side)];
        if (!live.ports.empty() || live.cleared || (side==Out && row.defer) || (other.ports.empty()&&!seeds.contains(a.id))) continue;
        auto& memory=a.history[side];
        if (memory.ports.empty()) continue;
        plan::Action base{a.id};
        try {
            for (auto& port:other.ports)
                read(catalog,p,opposite(side),port,other.settings.at(port),base,
                     orbit::action_sensors(row.links[In].ports.size()));
        } catch (const std::invalid_argument& e) {
            notice(result,a.id,side,"",e.what());
            continue;
        }
        Array review;
        auto prev=saved.find(a.id);
        // A newly learnt port in a different profile is not a new intention
        // here. Retain this selection's original basis, but solve it again
        // against today's reservations and other enabled actions.
        for (auto& port:memory.local_ports(p.layer_name)) {
            if (prev!=saved.end() && !has(prev->second.choices,port)) continue;
            auto choices=memory.options.at(port).entries();
            std::erase_if(choices,[&](auto& c){return !policy::belongs(c.origins,p.layer_name);});
            if (prev!=saved.end() && port==prev->second.port)
                choices={{prev->second.settings,{p.layer_name}}};
            Resources resolved;
            for (auto& [option,origins]:choices) {
                Profile proposal;
                proposal.instances=p.instances;
                try {
                    std::optional<SurfaceRecall> surface;
                    if(side==In&&View(option.data)["touchInput"].p){
                        // Unscoped legacy references follow the device board. A
                        // confirmed recording has its own settings and origins.
                        if(!origins.empty()&&!View(option.data)["touchInput"].list().empty()&&
                           !View(option.data)["passTouch"].flag()){
                            surface=recall_surface(p,a.id,port,option.data);
                            proposal.metadata=p.metadata;
                            object(proposal.metadata)["touchBoard"]=std::move(surface->board);
                        }else orbit::resolve_surface_references(catalog.layout.surface,option.data,port);
                        option.effective=signature(side,option.data);
                        // A candidate requiring confirmation must not hide a direct match.
                        if((!surface||surface->affected.empty())&&!resolved.insert(option.effective).second)continue;
                    }
                    auto data=restore(proposal,option);
                    auto action=base;
                    auto resources=surface?read(orbit::Catalog(proposal.metadata,p.connected),proposal,side,port,data,action):
                                           read(catalog,proposal,side,port,data,action);
                    valid(std::move(action));
                    if(surface&&!surface->affected.empty()){
                        auto item=describe(port,option,origins);
                        object(item)["keepCommon"]=Value{true};
                        object(item)["affected"]=strings(surface->affected);
                        review.push_back(std::move(item));
                        continue;
                    }
                    if (port.starts_with("group-") || port.starts_with("part-"))
                        review.push_back(describe(port,option,origins));
                    else pool[a.id].push_back({port,option,std::move(resources),origins,bool(surface)});
                } catch (const std::invalid_argument& e) {
                    notice(result,a.id,side,port,e.what());
                    // An absent physical resource cannot be resolved by
                    // asking the player to review a shared parameter set.
                    const std::string_view reason=e.what();
                    if(reason=="missing-field"||reason=="missing-sensor"||reason=="missing-surface")continue;
                    auto ref=View(option.data)["instanceId"].str();
                    if (!ref.empty() || port.starts_with("group-") || port.starts_with("part-") ||
                        string(e.what())=="projection-required") {
                        auto item=describe(port,option,origins);
                        if (p.instances.contains(ref)) {
                            object(item)["current"]=p.instances.at(ref);
                            Resources affected;
                            for (auto& [id,r]:p.rows) for (auto& [_,data]:r.links[In].settings)
                                if (View(data)["instanceId"].str()==ref) affected.insert(id);
                            object(item)["affected"]=strings(affected);
                        }
                        // Validate the same effective settings that an explicit
                        // pick would install. Do not offer a known-invalid route.
                        if(!ref.empty()){
                            try{
                                Profile selected;
                                selected.rows=p.rows;
                                selected.instances=p.instances;
                                auto data=restore(selected,option,Restore::Selected);
                                auto action=base;
                                read(catalog,selected,side,port,data,action);
                                valid(std::move(action));
                                if(!View(item)["affected"].list().empty())
                                    object(item)["keepCommon"]=Value{true};
                            }catch(const std::invalid_argument&){
                                object(item)["unavailable"]=Value{true};
                            }
                        }
                        review.push_back(std::move(item));
                    }
                }
            }
        }
        std::erase_if(review,[&](View item){
            return item["keepCommon"].flag()&&item["settings"]["touchInput"].p&&
                std::ranges::any_of(pool[a.id],[&](const auto& c){
                    return item["port"].str()==c.port&&signature(side,item["settings"])==c.preset.effective;
                });
        });
        if (!review.empty()) {
            for (auto& c:pool[a.id]) review.push_back(describe(c.port,c.preset,c.origins));
            pool.erase(a.id);
            pending(result,a.id,side,"review",std::move(review));
        }
    }
}

// Candidate selection is independent of the order of the rows. Check
// simultaneous restores only after allocation, never while collecting.
void check_surfaces(const Profile& p,const Pool& pool,std::map<string,policy::Allocation>& decisions){
    std::map<string,const Preset*> picks;
    for(auto& [id,d]:decisions)if(d.status==Status::Fill){
        auto& item=pool.at(id)[d.eligible.front()];
        if(item.restore_board)picks.emplace(id,&item.preset);
    }
    for(const auto& id:surface_conflicts(p,picks))decisions.at(id).status=Status::Review;
}
// Check proposals against one another before adding a new shared instance.
// Restoring a direction must never silently change a sibling's common settings.
Resources conflicts(const Pool& pool, const std::map<string,policy::Allocation>& decisions) {
    std::map<string,std::map<string,Resources>> claims;
    for (auto& [id,d]:decisions) if (d.status==Status::Fill) {
        View p(pool.at(id)[d.eligible.front()].preset.data);
        auto ref=p["instanceId"].str();
        auto def=p["operationTemplate"];
        if (ref.empty() || !def.p) continue;
        auto header=fields(def);
        header.erase("slots");
        if(header.contains("common"))orbit::omit_editor_view(object(header.at("common")));
        claims[identity({ref})][json::write(Value{header})].insert(id);
        for (auto& [slot,value]:def["slots"].object())
            claims[identity({ref,slot})][json::write(value)].insert(id);
    }
    Resources review;
    for (auto& [_,variants]:claims) if (variants.size()>1)
        for (auto& [key,rows]:variants) review.insert(rows.begin(),rows.end());
    return review;
}
}
// A draft may contain an incompatible opposite endpoint. A preset belongs
// to one port. Only a bind or compilation needs to validate the whole pair.
void check_setting(const Profile& p,const Action& a,Side side,const string& port,const Value& data) {
    plan::Action action{a.id};
    read(orbit::Catalog(p.metadata,p.connected),p,side,port,data,action);
}
void check_binding(const Profile& p,const Action& a,const Row& row,BindingCheck check) {
    orbit::Catalog catalog(p.metadata,p.connected);
    plan::Action action{a.id};
    auto sensors=check==BindingCheck::DeviceCopy?orbit::SensorCheck::Deferred:
        orbit::action_sensors(row.links[In].ports.size());
    for (auto side:sides) for (auto& port:row.links[side].ports)
        read(catalog,p,side,port,row.links[side].settings.at(port),action,sensors);
    valid(std::move(action));
}
void validate_ownership(const Profile& p) {
    Resources bindings, slots;
    for (auto& [id,row]:p.rows) for (auto side:sides)
        for (auto& [port,data]:row.links[side].settings) {
            View v(data);
            if (v["bindingId"].p)
                check(bindings.insert(required(v["bindingId"])).second,"duplicate binding identity");
            if (!v["instanceId"].p) continue;
            auto ref=required(v["instanceId"]);
            check(side==In && p.instances.contains(ref),"missing operation instance");
            auto definition=View(p.instances.at(ref));
            check(definition["endpoint"].str()==port,"wrong operation endpoint");
            for (auto& slot:list(v["slotIds"])) {
                check(definition["slots"][slot].get<Object>(),"missing operation slot");
                check(slots.insert(identity({ref,slot})).second,"duplicate operation slot");
            }
        }
}
void complete(Workspace& w,Result& result) {
    auto& p=w.current();
    std::array<Frozen,2> saved;
    for (auto& a:w.actions) if (p.rows.contains(a.id))
        for (auto side:sides) release(p,p.rows.at(a.id),a,side,saved[side]);
    for (auto side:sides) {
        orbit::Catalog catalog(p.metadata,p.connected);
        Pool pool;
        std::map<string,policy::Allocation> decisions;
        // A valid automatic choice retains its private preset across profiles.
        // If it cannot survive the current constraints, solve again with that
        // preference released *before* publishing any bindings or notices.
        // Each retry removes at least one preference.
        for(;;){
            Resources taken;
            pool.clear();
            Result trial;
            collect(w,catalog,side,saved[side],pool,taken,trial,result.seeds[p.layer_name]);
            policy::Choices choices;
            for (auto& [id,items]:pool) for (auto& item:items) choices[id].push_back(item.resources);
            decisions=policy::allocate(choices,taken);
            // Only base can see untagged legacy data. A known base receipt
            // wins over a legacy reference after compatibility and allocation.
            for(auto& [id,d]:decisions){
                if(d.status!=Status::Choice||!d.rivals.empty()||!p.layer_name.empty())continue;
                auto known=[&](size_t i){return !pool.at(id)[i].origins.empty();};
                if(std::ranges::any_of(d.eligible,known))std::erase_if(d.eligible,[&](size_t i){return !known(i);});
                if(d.eligible.size()==1)d.status=Status::Fill;
            }
            for(auto& id:conflicts(pool,decisions))decisions.at(id).status=Status::Review;
            if(side==In)check_surfaces(p,pool,decisions);
            if(std::erase_if(saved[side],[&](const auto& pair){
                auto it=decisions.find(pair.first);
                return it==decisions.end()||it->second.status!=Status::Fill;
            }))continue;
            result.pending.insert(result.pending.end(),trial.pending.begin(),trial.pending.end());
            result.notices.insert(result.notices.end(),trial.notices.begin(),trial.notices.end());
            break;
        }
        for (auto& [id,d]:decisions) {
            if (d.status!=Status::Fill) {
                Array options;
                for (auto i:d.eligible) {
                    auto& c=pool.at(id)[i];
                    options.push_back(describe(c.port,c.preset,c.origins));
                }
                pending(result,id,side,d.status==Status::Conflict?"conflict":d.status==Status::Choice?
                        "choice":"review",std::move(options),d.rivals);
                continue;
            }
            auto& c=pool.at(id)[d.eligible.front()];
            auto& row=p.rows.at(id);
            if(c.restore_board){
                auto proposed=recall_surface(p,id,c.port,c.preset.data);
                check(proposed.affected.empty(),"shared surface conflict");
                object(p.metadata)["touchBoard"]=std::move(proposed.board);
            }
            row.links[side].ports={c.port};
            row.links[side].implicit.erase(c.port);
            row.links[side].settings[c.port]=restore(p,c.preset);
            // On joining an empty layer the first recalled end anchors the
            // row. Only its counterpart depends on a subsequent re-solve.
            if(row.links[opposite(side)].ports.empty())continue;
            row.automatic=Value{Object{{name(side),Value{c.port}},{"settings",c.preset.data},
                {"choices",strings(saved[side].contains(id)?saved[side].at(id).choices:w.find(id).history[side].local_ports(p.layer_name))}}};
        }
    }
}
}
