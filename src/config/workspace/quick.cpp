#include "config/workspace/model.h"
#include "core/workspace/quick.h"

namespace mapper::config::workspace {
namespace {
policy::Pair detect(View cmd,const Resources& gates) {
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
}
void quick(Workspace& w,View cmd,Result& result,const Resources& hold_gates) {
    auto [input,output]=detect(cmd,hold_gates);
    check(input!="触摸板","select-surface-operation");
    auto& p=w.current();
    int best=4;
    std::vector<Hit> hits;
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
            if (values.empty()) values.push_back(Value{Object{}});
            return values;
        };
        if (rank<best) { hits.clear(); best=rank; }
        bool extra=(!l&&!left.ports.empty())||(!r&&!right.ports.empty())||
                   (!inputs.empty()&&!has(inputs,input))||(!outputs.empty()&&!has(outputs,output));
        for (auto& x:options(In,input)) for (auto& y:options(Out,output)) {
            bool confirm=rank!=0 && (rank==3 || extra || View(x)["trigger"].str("按下")!="按下" ||
                                    View(x)["instanceId"].p);
            hits.push_back({a.id,x,y,confirm});
        }
    }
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
        size_t n=1;
        auto used=[&](const string& s) {
            return std::any_of(w.actions.begin(),w.actions.end(),[&](auto& a){return a.title==s;});
        };
        while (used("新行为 "+std::to_string(n))) ++n;
        auto& a=w.actions.emplace_back();
        a.title="新行为 "+std::to_string(n); a.id=uuid();
        selected={a.id,Value{Object{}},Value{Object{}},false};
    } else selected=hits.at(cmd["choice"].integer(0));
    if(cmd["choiceAction"].p)check(selected.action==required(cmd["choiceAction"]),"quick choice changed");
    auto& a=w.find(selected.action);
    auto& row=p.rows[a.id];
    if (!row.links[In].settings.contains(input)) attach(w,a,In,input,selected.input);
    if (!row.links[Out].settings.contains(output)) attach(w,a,Out,output,selected.output);
    check_binding(p,a,row);
    result.affected.push_back(Value{a.id});
}
}
