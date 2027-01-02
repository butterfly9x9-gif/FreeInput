#include "config/workspace/layer_edit.h"
#include "core/workspace/quick.h"
#include "config/workspace/transaction.h"
#include "config/workspace/journal.h"
#include "config/workspace/projection.h"
#include "config/orbit/readers.h"
#include "config/orbit/physical.h"
#include "config/workspace/migration.h"

namespace mapper::config::workspace {
namespace {
// Resolve capabilities once per request. Editing a different device's
// profile uses its saved layout, including during a multi-command edit.
struct EditSource {
    std::optional<orbit::SourceLayout> live;
    explicit EditSource(View physical){
        if(physical.get<Object>())live=orbit::read_physical(physical);
    }
    const orbit::SourceLayout* for_profile(View profile)const{
        return live&&!orbit::source_mismatch(profile,*live)?&*live:nullptr;
    }
    void apply(Profile& profile)const{profile.connected=for_profile(profile.metadata);}
};
struct State {
    Value document;
    Array journal;
    Array pending, notices;
    Value learning{Object{}};
    int revision{};
    bool recovered{};
};
struct Future : std::runtime_error { using std::runtime_error::runtime_error; };

State unpack(View v) {
    if (v["schema"].get<json::Number>() && v["schema"].integer()!=1)
        throw Future("unsupported workspace version");
    State s;
    s.revision=v["revision"].integer(-1);
    check(s.revision>=0 && v["schema"].integer()==1 && v["document"].get<Object>(),"invalid workspace");
    (void)decode(v["document"]);
    s.document=*v["document"].p;
    auto log=v["journal"];
    check(!log.p || log.get<Array>(),"invalid journal");
    for (View item:log.list()) {
        required(item["id"]);
        check(item["changes"].get<Array>() && item["request"].get<string>(),"invalid journal entry");
    }
    s.journal=log.list();
    s.learning=Value{fields(v["learning"])};
    s.pending=v["pending"].list();
    s.notices=v["issues"].list();
    return s;
}
Value pack(const State& s) {
    return Value{Object{{"schema",number(1)},{"revision",number(s.revision)},
        {"document",s.document},{"journal",Value{s.journal}},
        {"learning",s.learning},{"pending",Value{s.pending}},{"issues",Value{s.notices}}}};
}
State load(policy::Lease& store) {
    bool broken=false;
    for (bool backup:{false,true}) {
        auto bytes=store.read(backup);
        if (!bytes) continue;
        try {
            auto state=unpack(json::parse(*bytes,storage_limits));
            state.recovered=backup;
            return state;
        } catch (const Future&) { throw; }
        catch (const std::logic_error&) { broken=true; }
        catch (const std::runtime_error&) { broken=true; }
        catch (const std::bad_variant_access&) { broken=true; }
    }
    check(!broken,"workspace and backup are invalid");
    return {};
}
// The choice index belongs to the pending set of one committed revision.
// Never reconstruct a projected preset from UI text, JSON equality or the
// current order of history entries.
Value selected_binding(const State& state,View cmd){
    check(cmd["revision"].integer(-1)==state.revision,"stale choice");
    auto id=required(cmd["action"]),side=required(cmd["side"]),port=required(cmd["port"]);
    for(View item:state.pending){
        if(item["action"].str()!=id||item["side"].str()!=side||item["layer"].str()!=cmd["layer"].str())continue;
        auto choice=item["options"].at(cmd["choice"].integer(-1));
        check(!choice["unavailable"].flag()&&choice["port"].str()==port&&choice["settings"].get<Object>(),"invalid choice");
        return Value{Object{{"op",Value{string("bind")}},{"action",Value{id}},
            {"layer",Value{cmd["layer"].str()}},{"side",Value{side}},{"port",Value{port}},{"settings",*choice["settings"].p},
            {"preset",Value{true}},{"keepCommon",Value{choice["keepCommon"].flag()}}}};
    }
    throw std::invalid_argument("choice no longer pending");
}
Value profile_ids(View document) {
    Array result;
    for (View p:document["profiles"].list()) result.push_back(Value{p["profileId"].str()});
    return Value{std::move(result)};
}
void verify_order(View expected, View current) {
    check(expected.list().size()<=current.list().size(),"undo identity conflict");
    for (size_t i=0;i<expected.list().size();++i)
        check(expected.at(i).str()==current.at(i).str(),"undo identity conflict");
}
string report(const State& s,Result result,Array delta,bool memory,bool repeated,View intent,const EditSource& source,bool execution_changed=false) {
    Object out{{"revision",number(s.revision)},{"document",s.document},{"changes",Value{std::move(delta)}},
        {"pending",Value{std::move(result.pending)}},{"issues",Value{std::move(result.notices)}},
        {"affected",Value{std::move(result.affected)}},
        {"recovered",Value{s.recovered}},{"repeated",Value{repeated}}};
    out["executionChanged"]=Value{execution_changed};
    out["requiresSurface"]=Value{false};
    const bool inspect=intent["inspect"].flag(true),editor=intent["view"].str()=="editor";
    View original=s.document;
    auto active=original["profiles"].at(original["profile"].integer());
    const auto& branches=active["behaviorLayers"].list();
    const bool pads=active["padDefaults"].p||std::any_of(branches.begin(),branches.end(),
        [](View layer){return layer["padDefaults"].p!=nullptr;});
    if(inspect||(editor&&pads)){
        auto review=orbit::inspect(json::write(s.document),source.for_profile(active));
        if(inspect)out["inspection"]=json::parse(orbit::explain(review));
        if(editor)out["padRoutes"]=Value{std::move(review.pad_routes)};
    }else if(editor)out["padRoutes"]=Value{Object{}};
    if(intent["catalog"].get<Array>())out["unsupported"]=Value{orbit::unsupported_outputs(intent["catalog"])};
    // A load or undo can expose an earlier on-disk revision. Leave its
    // journal and preconditions intact, and return the same settings as edits.
    if(intent["load"].flag()||repeated||intent["undo"].p){
        upgrade_parameters(out.at("document"));
        upgrade_choices(std::get<Array>(out.at("pending").data));
    }
    if(intent["view"].str()=="editor"){
        using Levels=policy::QuickLevels;
        out["quickRules"]=Value{Object{{"triggerOn",number(Levels::trigger_on)},{"triggerOff",number(Levels::trigger_off)},
            {"stickOn",number(Levels::stick_on)},{"stickOff",number(Levels::stick_off)},{"windowMs",number(Levels::window_ms)}}};
        if(intent["load"].flag())describe_editor(out);
        out["editor"]=project_editor(out.at("document"));
        project_choices(std::get<Array>(out.at("pending").data));
    }
    if (memory) out.emplace("state",pack(s));
    return json::write(Value{std::move(out)});
}
}
string transact(std::string_view request,policy::Lease* store) {
    auto input=json::parse(request,request_limits);
    View intent(input);
    check(intent.get<Object>() && (!store || !intent["state"].p),"invalid request");
    if(intent["import"].p){
        check(!store && intent.object().size()==1,"import is an isolated read-only operation");
        return json::write(migrate(intent["import"]));
    }
    bool memory=!store;
    bool editor=intent["view"].str()=="editor";
    State s=store?load(*store):intent["state"].p?unpack(intent["state"]):State{};
    bool fresh=std::holds_alternative<std::nullptr_t>(s.document.data);
    if (auto id=intent["exportProfile"];id.p) {
        check(!fresh && !intent["commands"].p && !intent["edits"].p && !intent["undo"].p,
              "export requires a saved workspace");
        if(intent["expected"].p)check(intent["expected"].integer(-1)==s.revision,"revision conflict");
        upgrade_parameters(s.document);
        return json::write(export_profile(decode(s.document),required(id)));
    }
    const EditSource source(intent["physical"]);
    if (intent["load"].flag()) {
        if(fresh&&intent["optional"].flag()){
            Object empty{{"revision",number(0)},{"document",Value{nullptr}}};
            if(editor)describe_editor(empty);
            return json::write(Value{std::move(empty)});
        }
        check(!fresh,"workspace not initialized");
        return report(s,{s.pending,s.notices,{}},{},memory,false,intent,source);
    }
    const bool preview=intent["preview"].flag();
    auto id=preview?string{}:required(intent["id"]);
    auto fingerprint=fields(intent);
    for(auto field:{"state","inspect","catalog"})fingerprint.erase(field);
    Value identity{std::move(fingerprint)};
    auto payload=json::compact(identity);
    for (View old:s.journal) if (!preview && old["id"].str()==id) {
        check(payload==old["request"].str()||json::write(identity)==old["request"].str(),"transaction id reused");
        return report(s,{s.pending,s.notices,{}},{},memory,true,intent,source);
    }
    check(intent["expected"].integer(-1)==s.revision,"revision conflict");
    check(fresh==bool(intent["document"].p),"initial document required only once");
    check(!intent["commands"].p || intent["commands"].get<Array>(),"commands must be an array");
    Value draft=fresh?*intent["document"].p:s.document;
    if(!intent["undo"].p)upgrade_parameters(draft);
    if(fresh){
        draft=encode(decode(draft));
        s.document=draft;
    }
    const auto& before=s.document;
    Result result;
    const bool update=intent["applied"].p!=nullptr;
    const bool confirmation=update||intent["started"].p;
    if(confirmation){
        check(!fresh&&!preview&&!intent["commands"].p&&!intent["edits"].p&&!intent["undo"].p,
              "start confirmation requires a committed revision");
        auto w=decode(draft);
        check(!update||!intent["started"].p,"ambiguous confirmation");
        const auto& profile=w.current().id;
        check(profile==required(intent[update?"applied":"started"]),"started profile changed");
        auto session=required(intent["session"]);
        if(update){
            View active(s.learning);
            check(active["session"].str()==session&&active["profile"].str()==profile,"stale mapping session");
        }else{
            check(View(s.learning)["session"].str()!=session,"session already started");
            s.learning=Value{Object{{"session",Value{session}},{"profile",Value{profile}}}};
        }
        // Compile only the saved selection. A confirmation must never resolve
        // new candidates or change what the player authorized.
        auto review=orbit::inspect(json::write(draft),source.live?&*source.live:nullptr);
        confirm_execution(w,review,object(object(s.learning)["basis"]),intent["gravityBlocked"].flag());
        draft=encode(w);
        result.pending=s.pending;
        result.notices=s.notices;
    }else if (auto undo=intent["undo"];undo.p) {
        check(!intent["commands"].p && !intent["edits"].p,"undo requires a separate transaction");
        auto target=required(undo);
        auto it=std::find_if(s.journal.begin(),s.journal.end(),[&](View v){return v["id"].str()==target;});
        check(it!=s.journal.end(),"unknown undo target");
        check(!View(*it)["confirmation"].flag(),"cannot undo an execution receipt");
        verify_order(View(*it)["actions"],View(draft)["actionIds"]);
        verify_order(View(*it)["profiles"],profile_ids(draft));
        revert(draft,View(*it)["changes"]);
        auto normalized=draft;
        upgrade_parameters(normalized);
        auto after=decode(normalized);
        source.apply(after.current());
        complete_all(after,result);
        // Recompute diagnostics without publishing a second round of changes.
        // Undo restores the exact pre-transaction snapshot.
    } else {
        auto edits=intent["edits"];
        if(edits.p)check(!fresh&&edits.get<Array>(),"invalid editor changes");
        if(!edits.list().empty()){
            if(editor)draft=project_editor(std::move(draft));
            apply_draft(draft,edits);
            if(editor)collect_editor(draft);
            retain_history(draft,before);
            upgrade_parameters(draft);
        }else if(editor&&fresh)collect_editor(draft);
        auto w=decode(draft);
        source.apply(w.current());
        for (View cmd:intent["commands"].list()){
            if(cmd["op"].str()=="bind"&&cmd["variant"].p&&cmd["revision"].p)
                check(cmd["revision"].integer(-1)==s.revision,"stale choice");
            if(cmd["op"].str()=="choose"){
                check(!fresh&&edits.list().empty()&&intent["commands"].list().size()==1,
                      "choice requires a committed revision");
                auto binding=selected_binding(s,cmd);
                scoped_command(w,binding,result);
            }else scoped_command(w,cmd,result);
            source.apply(w.current());
        }
        bool unresolved=!result.pending.empty();
        if (unresolved && !preview) throw std::invalid_argument("review required before commit");
        complete_all(w,result);
        validate_ownership(w.current());
        draft=encode(w);
    }
    auto delta=changes(before,draft);
    const bool execution_changed=!confirmation&&(fresh||std::any_of(delta.begin(),delta.end(),[](View entry){
        auto path=entry["path"];
        auto root=path.at(0).str();
        if(editor_change(path))return false;
        if(root=="profiles"&&path.list().size()==3&&path.at(2).str()=="name")return false;
        return root!="noGhost"&&root!="mouseRoles"&&root!="captureKey"&&root!="hideController";
    }));
    s.document=std::move(draft);
    // A device change may replace choices without editing the document.
    // The published choice indices must always belong to one revision.
    const bool choices_changed=s.pending.size()!=result.pending.size()||
        (!s.pending.empty()&&json::write(Value{s.pending})!=json::write(Value{result.pending}));
    s.pending=result.pending;
    s.notices=result.notices;
    bool publish=!preview && (fresh||(confirmation&&!update)||!delta.empty()||choices_changed||s.recovered);
    if (publish) {
        check(s.revision<2147483646,"revision limit");
        s.revision=s.recovered?store->recovery_revision(s.revision+2):s.revision+1;
        Object transaction{{"id",Value{id}},{"request",Value{std::move(payload)}},
            {"actions",*View(s.document)["actionIds"].p},{"profiles",profile_ids(s.document)},
            {"changes",Value{delta}}};
        if(confirmation)transaction["confirmation"]=Value{true};
        record(s.journal,std::move(transaction));
    }
    // An inspect=false write must still leave a compilable-size document.
    if(publish)(void)json::parse(json::write(s.document));
    auto output=report(s,std::move(result),std::move(delta),memory&&!preview,false,intent,source,execution_changed);
    if (publish && store) {
        auto bytes=json::compact(pack(s));
        // Validate the final envelope before exchanging the only good copy.
        (void)unpack(json::parse(bytes,storage_limits));
        store->publish(bytes,s.recovered);
    }
    return output;
}
}
