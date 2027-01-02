#include "config/orbit/readers.h"

namespace mapper::config::orbit {
namespace {
using plan::Signal;
using plan::Operation;
using G=runtime::Gesture;

View resolve_zone(View board,View row,const string& key){
    const auto zone=id(row["area"]["id"],key+".area.id");
    View found{};
    for(View entry:board["zones"].list())if(entry["id"].str()==zone){
        require(!found.p,"unresolved-region",key,zone);
        found=entry;
    }
    require(found.p,"unresolved-region",key,zone);
    for(auto [origin,size]:{std::pair{"x","w"},std::pair{"y","h"}}){
        const double a=found[origin].num(),b=found[size].num(100);
        require(a>=0&&b>0&&a+b<=100.000001,"invalid-region",key,zone);
    }
    return found;
}

// Resolve a slot against the current board. Legacy v1-v5 areas may only
// carry geometry. Never synthesize an absent region from binding history.
Value operation(View board,View zone,View op,const string& key){
    auto input=zone["input"];
    const auto type=id(op["type"],key+".type");
    if(board["version"].integer()>=6){
        require(input.get<Object>(),"unresolved-region",key,zone["id"].str());
        require(!op["id"].str().empty(),"unresolved-slot",key);
    }
    if(!input.p)return *op.p;
    require(input["type"].str()==type,"region-type-conflict",key,type);
    auto slot=op["id"].str();
    if(input["gestures"].p){
        auto gesture=input["gestures"][op["trigger"].str("按下")];
        require(gesture.p&&gesture["id"].str()==slot&&gesture["type"].str()==type&&
                gesture["trigger"].str("按下")==op["trigger"].str("按下"),"unresolved-slot",key,slot);
        return *gesture.p;
    }
    if(!input["slots"].p){
        require(input["id"].str()==slot,"unresolved-slot",key,slot);
        return *input.p;
    }
    Object fields=input.object();
    fields.erase("slots");
    int matches=0;
    for(View item:input["slots"].list())if(item["id"].str()==slot){
        ++matches;
        // A slot contributes only its local selection. It cannot replace
        // the region type, speed, origin or other shared settings.
        for(auto& [k,v]:item.object()){
            require(k=="id"||(type=="swipe"?k=="direction":k=="range"),
                    "common-in-slot",key,k);
            fields[k]=v;
        }
    }
    require(matches==1&&!slot.empty(),"unresolved-slot",key,slot);
    return Value{std::move(fields)};
}

void resolved_row(Value& row,View zone,const Value& op){
    auto& binding=std::get<Object>(row.data);
    binding["op"]=op;
    auto& area=std::get<Object>(binding.at("area").data);
    for(auto field:{"x","y","w","h","name"}){
        if(auto v=zone[field];v.p)area[field]=*v.p;
        else area.erase(field);
    }
}
void orientation(View board,Value& data){
    if(!View(data)["orientation"].p&&!board["angle"].num()&&!board["flipX"].flag()&&!board["flipY"].flag())return;
    Object values;
    for(auto key:{"angle","flipX","flipY"})if(board[key].p)values[key]=*board[key].p;
    std::get<Object>(data.data)["orientation"]=Value{std::move(values)};
}
}

void resolve_surface_references(View board,Value& params,const string& key){
    View v(params);
    if(!v["touchInput"].get<Array>()||(v["passTouch"].flag()&&board["raw"].flag(v["touchMode"].str()=="raw")))return;
    for(auto& item:std::get<Array>(std::get<Object>(params.data).at("touchInput").data)){
        View row(item);
        auto zone=resolve_zone(board,row,key);
        auto op=operation(board,zone,row["op"],key);
        resolved_row(item,zone,op);
    }
    orientation(board,params);
}

void Inputs::raw_surface(plan::Action& action,const string& port,const string& binding){
    runtime::Channel channel{};
    channel.type=runtime::Channel::Type::Signal;
    channel.source=catalog.layout.source(port);
    channel.touch.emplace();
    plan::Input in{};
    in.binding=binding;
    in.signal=Signal::Contacts;
    in.processor=std::make_shared<const plan::Processor>(plan::Processor{
        direct_owner(binding),"surface/0",Operation::Direct,channel,{}});
    action.inputs.push_back(std::move(in));
}

void Inputs::surface(plan::Action& action,const string& port,View p,const string& key,Value* effective){
    if(effective)*effective=port_settings(p,{});
    auto board=catalog.layout.surface;
    const auto rows=p["touchInput"].list();
    const bool raw=p["passTouch"].flag()&&(rows.empty()||board["raw"].flag(p["touchMode"].str()=="raw"));
    const string base=p["bindingId"].p?id(p["bindingId"],key):identity({action.id,"in","surface/0"});
    if(raw){
        require(board["raw"].flag(true),"inactive-surface",key);
        return raw_surface(action,port,base);
    }
    runtime::Channel channel{};
    channel.type=runtime::Channel::Type::Signal;
    channel.source=catalog.layout.source(port);
    require(!board["raw"].flag(),"inactive-surface",key);
    require(!rows.empty()&&rows.size()<=256,"missing-region",key);
    if(effective)orientation(board,*effective);
    size_t ordinal=0;
    for(View row:rows){
        const auto z=resolve_zone(board,row,key);
        const auto zone=z["id"].str();
        auto data=operation(board,z,row["op"],key);
        if(effective){
            auto& items=std::get<Object>(effective->data).at("touchInput");
            resolved_row(std::get<Array>(items.data)[ordinal++],z,data);
        }
        View op(data);
        const auto type=op["type"].str();
        const bool button=type=="contact"||type=="click";
        const bool vector=type=="stick"||type=="delta";
        const bool swipe=type=="swipe";
        require(button||vector||swipe||type=="position","unknown-surface-mode",key,type);
        plan::Input in{};
        channel.touch=catalog.layout.touch_region(z,op);
        auto& touch=*channel.touch;
        touch.area=zone;
        touch.active_directions=0;
        string slot="point";
        if(button){
            in.signal=Signal::TouchButton;
            subscribe(in,port,op);
            in.rule.exclusive=op["exclusive"].flag();
            slot=op["trigger"].str("按下");
        }else if(swipe){
            auto ways=op["ways"].str("4");
            require(ways=="free"||ways=="4"||ways=="8","invalid-directions",key);
            require(touch.direction>=0&&touch.direction<8&&(touch.free||touch.direction%(8/touch.ways)==0),
                    "invalid-direction",key);
            in.signal=Signal::TouchButton;
            in.rule.gesture=G::Pulse;
            slot=touch.free?"any":std::to_string(touch.direction);
            in.swipe_mask=touch.free?255u:1u<<touch.direction;
        }else if(vector){
            in.signal=type=="stick"?Signal::TouchVector:Signal::Delta;
            if(op["range"].p)in.region=region(op["range"]);
            slot=op["id"].str("whole");
        }else in.signal=Signal::Position;
        // A board owns one contact tracker per typed area. A direction or
        // sector subscribes to the result without owning another tracker.
        auto owner=identity({"surface",zone,type});
        auto& node=shared[owner];
        if(!node)node=std::make_shared<const plan::Processor>(plan::Processor{
            owner,"surface/0",button||swipe?Operation::Gestures:Operation::Sectors,channel,{}});
        in.processor=node;
        in.slot=slot;
        in.binding=identity({base,owner,slot});
        action.inputs.push_back(std::move(in));
    }
}
}
