#include "config/workspace/model.h"
#include "config/orbit/readers.h"
#include "core/workspace/quick.h"

namespace mapper::config::workspace {
namespace {
policy::Pair detect(View cmd,const Resources& gates) {
    if(auto sample=cmd["padSample"];sample.p){
        const auto keys=list(sample["down"]),previous=list(sample["held"]);
        Resources down(keys.begin(),keys.end()),held(previous.begin(),previous.end());
        for(bool stick:{false,true}){
            std::map<string,double> levels;
            for(auto& [port,value]:sample[stick?"sticks":"travel"].object())
                levels[port]=View(value).num(-1);
            policy::QuickLevels::apply(down,held,levels,stick);
        }
        for(auto& key:gates)down.erase(key);
        check(down.size()==1,"ambiguous quick pair");
        if(cmd["input"].p)check(required(cmd["input"])==*down.begin(),"quick input changed");
        return {*down.begin(),required(cmd["output"])};
    }
    if (!cmd["samples"].p) return {required(cmd["input"]),required(cmd["output"])};
    policy::QuickWindow window;
    for (View sample:cmd["samples"].list()) {
        auto inputs=list(sample["down"]), outputs=list(sample["outputs"]);
        std::map<string,double> travel;
        for (auto& [port,value]:sample["travel"].object()) travel[port]=View(value).num(-1);
        for(const auto& gate:gates){
            std::erase(inputs,gate);
            travel.erase(gate);
        }
        auto time=sample["ms"].integer(-1);
        check(time>=0,"missing quick timestamp");
        auto hit=window.sample(time,{inputs.begin(),inputs.end()},{outputs.begin(),outputs.end()},travel);
        if (hit) return *hit;
    }
    throw std::invalid_argument("unfinished quick window");
}
struct Hit {
    string action;
    Value input,output;
    bool confirm;
};
// Evaluate a complete row with the exact attachment and compilation steps
// used at commit. Rejected alternatives must not change rank or own slots.
void pair_into(Profile& p,const Action& a,const string& input,const string& output,const Hit& hit){
    auto& row=p.rows[a.id];
    if(!row.links[In].settings.contains(input))attach(p,a,In,input,hit.input);
    if(!row.links[Out].settings.contains(output))attach(p,a,Out,output,hit.output);
    check_binding(p,a,row);
    validate_ownership(p);
}
}
void quick(Workspace& w,View cmd,Result& result,const Resources& hold_gates) {
    auto [input,output]=detect(cmd,hold_gates);
    check(!hold_gates.contains(input),"held layer input");
    check(input!="触摸板","select-surface-operation");
    auto& p=w.current();
    for(View pair:defaults_for_scope(w)){
        if(pair["input"].str()==input&&pair["output"].str()==output&&
           !pair["occupied"].flag()&&!pair["disabled"].flag())return;
    }
    // Only a genuinely absent side receives defaults. Existing bindings and
    // layer-local historical settings, including an explicit {}, have priority.
    const auto defaults=orbit::pad_pair(orbit::Catalog(p.metadata,p.connected),input,output);
    int best=4;
    std::vector<Hit> hits;
    string existing_error;
    for (auto& a:w.actions) {
        const Row empty;
        auto& row=p.rows.contains(a.id)?p.rows.at(a.id):empty;
        auto& left=row.links[In]; auto& right=row.links[Out];
        bool l=left.settings.contains(input), r=right.settings.contains(output);
        auto& ins=a.history[In]; auto& outs=a.history[Out];
        const auto inputs=ins.local_ports(p.layer_name),outputs=outs.local_ports(p.layer_name);
        int rank=policy::rank_pair(l,r,left.ports.empty(),right.ports.empty(),
                                   l||has(inputs,input),r||has(outputs,output));
        if (rank>best || rank==4) continue;
        auto options=[&](Side s,const string& port) {
            std::vector<Value> values;
            auto& b=row.links[s];
            auto& m=a.history[s];
            if (b.settings.contains(port)) values.push_back(b.settings.at(port));
            else if (m.options.contains(port)) {
                const auto& presets=m.options.at(port);
                for (auto i:presets.local(p.layer_name)) values.push_back(presets.at(i).data);
            }
            if (values.empty()) values.push_back(s==In?defaults.source:defaults.target);
            return values;
        };
        bool extra=(!l&&!left.ports.empty())||(!r&&!right.ports.empty())||
                   (!inputs.empty()&&!has(inputs,input))||(!outputs.empty()&&!has(outputs,output));
        for (auto& x:options(In,input)) for (auto& y:options(Out,output)) {
            bool confirm=rank!=0 && (rank==3 || extra || View(x)["trigger"].str("按下")!="按下" ||
                                    View(x)["instanceId"].p);
            Hit hit{a.id,x,y,confirm};
            try {
                auto trial=p;
                pair_into(trial,a,input,output,hit);
            } catch(const std::invalid_argument& e) {
                if(rank==0)existing_error=e.what();
                continue;
            }
            if(rank<best){ hits.clear(); best=rank; }
            hits.push_back(std::move(hit));
        }
    }
    if(hits.empty()&&!existing_error.empty()&&!cmd["create"].flag())throw std::invalid_argument(existing_error);
    if (!cmd["choice"].p && !cmd["create"].flag() && (hits.size()>1 || (!hits.empty() && hits[0].confirm))) {
        Array choices;
        for (auto& hit:hits) choices.push_back(Value{Object{{"action",Value{hit.action}},
            {"input",hit.input},{"output",hit.output}}});
        result.pending.push_back(Value{Object{{"kind",Value{string("quick")}},{"options",Value{choices}}}});
        return;
    }
    Hit selected;
    if (cmd["create"].flag() || hits.empty()) {
        check(!cmd["choice"].p,"unknown quick choice");
        auto& a=numbered_action(w);
        selected={a.id,defaults.source,defaults.target,false};
    } else selected=hits.at(cmd["choice"].integer(0));
    if(cmd["choiceAction"].p)check(selected.action==required(cmd["choiceAction"]),"quick choice changed");
    auto& a=w.find(selected.action);
    pair_into(p,a,input,output,selected);
    result.affected.push_back(Value{a.id});
}
}
