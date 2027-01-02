#include "config/workspace/projection.h"
#include "config/orbit/readers.h"

namespace mapper::config::workspace {
Array defaults_for_scope(const Workspace& w){
    const auto& profile=w.profiles.at(w.active);
    if(!View(profile.metadata)["padDefaults"].p)return {};
    auto draft=active_projection(w);
    auto review=orbit::inspect_base(draft,profile.connected);
    return std::move(std::get<Array>(review.pad_routes.at("").data));
}
namespace {
// Ignore presentation and identity generated while the editor is open.
string edited_signature(Side side,Value data){
    auto& p=object(data);
    p.erase("editOperation");
    return signature(side,data);
}
}
void promote_pad(Workspace& w,View cmd,Result& result){
    const auto input=required(cmd["input"]),output=required(cmd["output"]);
    const auto side=required(cmd["side"]);
    check(side=="in"||side=="out","invalid pad side");
    const bool in=side=="in";
    const auto routes=defaults_for_scope(w);
    auto available=[&](View r){
        return r["input"].str()==input&&!r["occupied"].flag()&&!r["disabled"].flag();
    };
    auto it=std::find_if(routes.begin(),routes.end(),[&](View r){
        return available(r)&&r["output"].str()==output;
    });
    check(it!=routes.end(),"default mapping changed");
    View route(*it);
    Value settings{fields(cmd["settings"])};
    const auto prior=cmd["initial"].p?cmd["initial"]:route[in?"source":"target"];
    const auto end=in?In:Out;
    if(!cmd["settings"].p||edited_signature(end,settings)==edited_signature(end,*prior.p))return;
    auto& action=numbered_action(w);
    auto& profile=w.current();
    auto& row=profile.rows[action.id];
    row.extra["member"]=Value{true};
    Value source=in?settings:*route["source"].p;
    // Raw and projected sensor streams must change atomically.
    if(!in&&input=="陀螺仪"&&View(settings)["analogOutput"]["imuMode"].str()=="match")
        source=json::parse(R"({"motion":{"mode":"简单"}})");
    check(!View(source)["instanceId"].p&&!View(source)["bindingId"].p,"unexpected existing operation");
    if(View(source)["editOperation"].p){
        object(object(source)["editOperation"])["id"]=Value{uuid()};
        collect_input(source,input,action.id);
    }
    attach(profile,action,In,input,source);
    // Destination edits own one destination. Physical edits can share only
    // routes which already had identical input rules.
    for(View r:routes){
        if(!available(r))continue;
        if(in ? r["group"].str()!=route["group"].str() : r["output"].str()!=output)continue;
        Value target=in?*r["target"].p:settings;
        if(in&&input=="陀螺仪"&&View(settings)["motion"]["mode"].str()!="穿透")
            target=json::parse(R"({"analogOutput":{"type":"imu","imuMode":"match","space":"local_yaw"}})");
        attach(profile,action,Out,r["output"].str(),target);
    }
    check_binding(profile,action,row);
    result.affected.emplace_back(Value{action.id});
}
}
