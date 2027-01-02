#include "config/orbit/readers.h"
#include <charconv>

namespace mapper::config::orbit {
namespace {
Value number(double n){
    char buf[64];
    auto result=std::to_chars(buf,buf+sizeof buf,n);
    if(result.ec!=std::errc{}||!std::isfinite(n))throw std::invalid_argument("invalid plan number");
    return Value{json::Number{string(buf,result.ptr)}};
}
template<class Enum,size_t N>
Value name(Enum e,const char* const (&names)[N]){
    if(size_t(e)>=N)throw std::logic_error("unknown contract enum");
    return Value{string(names[size_t(e)])};
}
Value ids(const std::vector<string>& list){
    Array values;
    for(auto& item:list)values.push_back(Value{item});
    return Value{std::move(values)};
}
Value xy(core::geometry::Vec v){return Value{Array{number(v.x),number(v.y)}};}
Value describe(const runtime::Curve& curve){
    Array nodes;
    for(const auto& k:curve.knots)nodes.push_back(Value{Array{number(k.x),number(k.y)}});
    return Value{Object{{"inverse",Value{curve.inverse}},{"smooth",Value{!curve.knots.empty()&&curve.knots.front().smooth}},
                        {"points",Value{std::move(nodes)}}}};
}
Value describe(const runtime::Stage& stage){
    auto triple=[](const runtime::Triple& values){
        return Value{Array{number(values[0]),number(values[1]),number(values[2])}};
    };
    Object data{{"enabled",Value{stage.on}},{"shape",name(stage.shape,{"round","ellipse","axial"})},
                {"dead",triple(stage.dead)},{"end",triple(stage.end)},{"filter",Value{stage.filter}}};
    if(stage.acceleration){
        Array axes;
        for(const auto& axis:stage.gains)
            axes.push_back(Value{Object{{"low",number(axis.low)},{"high",number(axis.high)},
                {"start",number(axis.start)},{"end",number(axis.finish)},{"curve",describe(axis.curve)}}});
        data["acceleration"]=Value{std::move(axes)};
    }
    return Value{std::move(data)};
}
Value describe(const plan::Processor& p){
    Object data{{"id",Value{p.owner}},{"endpoint",Value{p.endpoint}},{"members",ids(p.dependencies)},
        {"kind",name(p.operation,{"direct","gestures","ranges","regions","pose"})}};
    if(auto& m=p.channel.motion){
        data["mode"]=name(m->mode,{"raw","pose","simple","gravity","space","ray"});
        data["gate"]=name(m->gate,{"hold","pause","toggle"});
        data["flat"]=describe(m->flat);
        data["space"]=describe(m->space);
        data["sign"]=xy(m->sign);
        data["axes"]=Value{Array{number(m->horizontal),number(m->vertical)}};
    }
    if(auto& s=p.channel.stick){
        data["shape"]=name(s->shape,{"round","ellipse","axial"});
        data["dead"]=xy(s->dead);
        data["end"]=xy(s->end);
        data["center"]=xy(s->center);
        data["rotationRad"]=number(s->angle);
    }
    return Value{std::move(data)};
}
Value describe(const plan::Input& input){
    const auto& r=input.rule;
    Object data{{"binding",Value{input.binding}},{"owner",Value{input.processor->owner}},
        {"slot",Value{input.slot}},{"members",ids(input.members)},
        {"signal",name(input.signal,{"button","direction","scalar","vector","angular-rate","posture",
                                    "six-axis","touch-button","touch-vector","contacts","position","delta"})}};
    if(input.pose){
        const auto& c=input.pose->config;
        data["thresholdDeg"]=number(c.threshold_deg);
        data["releaseDeg"]=number(c.hysteresis_deg);
        data["hold"]=Value{c.hold};
        data["windowSeconds"]=number(c.window_seconds);
    }else if(input.region){
        const auto& zone=*input.region;
        data["region"]=Value{Object{{"whole",Value{zone.whole()}},{"sector",Value{zone.sector}},
            {"lower",number(zone.lo)},{"upper",number(zone.hi)},{"start",number(zone.start)},
            {"width",number(zone.width)},{"direction",number(zone.direction)}}};
        if(zone.hold)data["holdBand"]=Value{Array{number(zone.hold->lo),number(zone.hold->hi)}};
    }else if(input.processor->operation==plan::Operation::Gestures){
        data["gesture"]=name(r.gesture,{"press","release","hold","double","chord","range","pulse"});
        data["durationMs"]=number(double(r.duration)/runtime::ms);
        data["exclusive"]=Value{r.exclusive};
        if(r.gesture==runtime::Gesture::Chord){
            data["order"]=name(r.chord.mode,{"held","unordered","ordered"});
            data["match"]=name(r.chord.match,{"any","all"});
        }
    }else if(r.gesture==runtime::Gesture::Range){
        data["band"]=Value{Array{number(r.lower/100.),number(r.upper/100.)}};
        if(r.hold)data["holdBand"]=Value{Array{number(r.hold->lo/100.),number(r.hold->hi/100.)}};
    }
    return Value{std::move(data)};
}
Value describe(const plan::Output& out){
    const auto& r=out.route;
    Object data{{"binding",Value{out.binding}},{"endpoint",Value{out.endpoint}},{"resources",ids(out.resources)},
        {"transfer",name(out.transfer,{"button","wheel","directions","fixed","speed","continuous",
            "angle","relative","raw-motion","match","raw-touch","absolute","offset"})}};
    using K=runtime::Route::Kind;
    if(r.kind==K::Analog||r.kind==K::Mouse){
        data["projection"]=name(r.projection,{"vector","split","x","y"});
        auto axes=[&](const auto& pair){
            data["scale"]=xy({pair.x.scale,pair.y.scale});
            data["curves"]=Value{Array{describe(pair.x.curve),describe(pair.y.curve)}};
        };
        if(auto pad=std::get_if<runtime::PadTravel>(&r.transfer)){
            axes(*pad);
            data["full"]=xy(pad->full);
        }else if(auto axis=std::get_if<runtime::AxisTravel>(&r.transfer))axes(*axis);
        else if(auto speed=std::get_if<runtime::MouseSpeed>(&r.transfer))axes(*speed);
        else if(auto view=std::get_if<runtime::MouseView>(&r.transfer)){
            data["countsPerDegree"]=xy(view->counts_per_degree);
            data["follow"]=Value{view->follow};
            data["turnMs"]=number(view->timing.half_turn/runtime::ms);
            data["timeExponent"]=number(view->timing.exponent);
        }else data["fixed"]=xy(std::get<runtime::FixedTravel>(r.transfer).offset);
    }else if(r.kind==K::Motion){
        data["limitDps"]=number(r.limitDps);
        data["space"]=number(r.space);
        data["sign"]=xy(r.sign);
    }else if(r.kind==K::Digital){
        data["latch"]=Value{out.effect.latch};
        data["repeatHz"]=number(out.effect.hz);
        data["notches"]=number(out.effect.notches);
    }
    return Value{std::move(data)};
}
Value problem(const string& action,const Issue& issue){
    Object data{{"action",Value{action}},{"code",Value{issue.code}},
        {"field",Value{issue.field}},{"detail",Value{issue.detail}}};
    if(!issue.reason.empty())data.emplace("reason",Value{issue.reason});
    return Value{std::move(data)};
}
Value layer_problem(const Review::LayerDiagnostic& d){
    using Kind=Review::LayerDiagnostic::Kind;
    Value result=problem(d.action,d.issue);
    auto& fields=std::get<Object>(result.data);
    fields.emplace("layer",Value{d.layer});
    fields.emplace("layerName",Value{d.label});
    if(d.kind!=Kind::Note){
        // Keep the v1 envelope for existing clients, plus the full cause.
        auto unavailable=d.kind==Kind::Unavailable;
        fields.emplace("cause",problem(d.action,d.issue));
        fields["code"]=Value{string(unavailable?"layer-unavailable":"layer-invalid")};
        fields["field"]=Value{d.label};
        fields["detail"]=Value{unavailable?d.issue.code+" "+d.issue.field+" "+d.issue.detail:d.issue.code};
    }
    return result;
}
}
string explain(const Review& review){
    const auto& graph=review.compilation.graph;
    Array nodes,actions,issues,notes;
    Object fields;
    for(auto& [key,value]:review.fields)fields[key]=Value{value};
    for(auto& [_,p]:graph.processors)nodes.push_back(describe(*p));
    std::set<string> targets;
    // Count compiled actions, including implicit routes. A valid, empty
    // layer still participates in activation. An unavailable layer cannot.
    std::vector<size_t> counts(graph.layers.size()+1);
    for(auto& action:graph.actions){
        ++counts.at(action.layer);
        Array inputs,outputs,routes;
        for(auto& input:action.inputs)inputs.push_back(describe(input));
        for(auto& output:action.outputs){
            outputs.push_back(describe(output));
            targets.insert(output.resources.begin(),output.resources.end());
        }
        for(auto& route:action.edges)routes.push_back(Value{Object{
            {"input",Value{action.inputs.at(route.input).binding}},
            {"output",Value{action.outputs.at(route.output).binding}},
            {"conversion",name(route.conversion,{"reject","need-projection","edge","hold","impulse",
                "direction-bits","fixed-value","direction-to-turn","normalize","velocity",
                "integrate","relative-delta","passthrough","match-space","absolute-point","offset-point","displacement-to-turn","press-travel"})}
        }});
        actions.push_back(Value{Object{{"id",Value{action.id}},{"name",Value{review.names.at(action.id)}},
            {"inputs",Value{std::move(inputs)}},{"outputs",Value{std::move(outputs)}},{"routes",Value{std::move(routes)}}}});
        const auto& admitted=action.layer?review.layer_ports.at(graph.layers.at(action.layer-1).id):review.admitted;
        if(auto it=admitted.find(action.id);it!=admitted.end()&&it->second.implicit)
            std::get<Object>(actions.back().data)["implicit"]=Value{true};
        if(action.layer)std::get<Object>(actions.back().data)["layer"]=Value{graph.layers.at(action.layer-1).id};
    }
    for(auto& [key,issue]:review.compilation.rejected)issues.push_back(problem(key,issue));
    for(auto& [key,items]:review.notes)for(auto& issue:items)notes.push_back(problem(key,issue));
    Array layers;
    auto summary=[&](const string& id,const string& label,bool available,size_t count){
        layers.push_back(Value{Object{{"id",Value{id}},{"name",Value{label}},
            {"available",Value{available}},{"actions",number(int(count))}}});
    };
    for(size_t i=0;i<graph.layers.size();++i)
        summary(graph.layers[i].id,graph.layers[i].label,true,counts[i+1]);
    for(const auto& d:review.layer_diagnostics){
        notes.push_back(layer_problem(d));
        if(d.kind==Review::LayerDiagnostic::Kind::Unavailable)summary(d.layer,d.label,false,0);
    }
    return json::write(Value{Object{{"version",number(1)},{"readOnly",Value{true}},
        {"profile",Value{graph.profile}},{"device",Value{review.device}},{"fields",Value{std::move(fields)}},
        {"processors",Value{std::move(nodes)}},{"actions",Value{std::move(actions)}},
        {"layers",Value{std::move(layers)}},{"targets",ids({targets.begin(),targets.end()})},
        {"issues",Value{std::move(issues)}},{"notes",Value{std::move(notes)}}}});
}
}
