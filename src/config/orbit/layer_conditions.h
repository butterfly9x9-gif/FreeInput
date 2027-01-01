#pragma once
#include "config/orbit/readers.h"

namespace mapper::config::orbit {
// A single legacy hold/toggle is a one-condition layer. Workspace drafts,
// quick capture and execution must all interpret the same representation.
inline void visit_conditions(View layer,auto visit){
    const auto list=layer["conditions"];
    if(!list.p){
        auto mode=layer["mode"].str();
        require(mode=="hold"||mode=="toggle","invalid-layer-mode",mode);
        visit(layer,mode);
        return;
    }
    require(list.get<Array>()&&!list.list().empty()&&list.list().size()<=32,
            "invalid-layer-conditions","conditions");
    for(View item:list.list())visit(item,id(item["event"],"event"));
}

inline void read_conditions(plan::Layer& layer,View document,const Catalog& catalog,
                            const plan::Graph* graph=nullptr){
    using Event=runtime::Condition::Event;
    using Signal=runtime::ConditionSource::Signal;
    using Type=runtime::Channel::Type;
    static const std::map<string,Event> events{{"hold",Event::Hold},{"toggle",Event::Toggle},
        {"press",Event::Press},{"release",Event::Release},{"long",Event::Long},{"double",Event::Double}};
    static const std::map<string,int> sectors{{"up",0},{"upRight",1},{"right",2},{"downRight",3},
        {"down",4},{"downLeft",5},{"left",6},{"upLeft",7}};
    bool enter=false,latched=false,exit=false;
    visit_conditions(document,[&](View item,const string& event){
        auto& t=layer.triggers.emplace_back();
        auto& c=t.condition;
        require(events.contains(event),"invalid-layer-mode",event);
        require(!item["exit"].p||item["exit"].get<bool>(),"invalid-layer-condition","exit");
        c.rule.exit=item["exit"].flag();
        c.rule.event=events.at(event);
        require(!c.rule.exit||(event!="hold"&&event!="toggle"),"invalid-layer-exit",event);
        if(event=="long"||event=="double"||(event=="hold"&&item["ms"].p))
            c.rule.duration=runtime::Time(bounded(item,"ms",event=="double"?250:400,1,
                event=="double"?3000:60000))*runtime::ms;
        else require(!item["ms"].p,"invalid-layer-duration",event);
        enter|=!c.rule.exit;
        exit|=c.rule.exit||event=="toggle";
        latched|=!c.rule.exit&&event!="hold"&&event!="toggle";
        if(item["system"].p){
            const auto state=item["state"].str();
            require(item["system"].str()=="cursor"&&(state=="visible"||state=="hidden")&&
                    (event=="hold"||event=="press"),"invalid-layer-system",state);
            for(const auto& [k,_]:item.object())
                require(k=="system"||k=="state"||k=="event"||k=="exit","invalid-layer-system-field",k);
            c.signal=state=="visible"?Signal::CursorVisible:Signal::CursorHidden;
            return;
        }
        const auto port=id(item["port"],"layer.port");
        auto field=catalog.resolve(port);
        t.endpoint=field.endpoint;
        c.source=catalog.layout.source(port);
        require(!item["click"].p||(item["click"].get<bool>()&&field.endpoint=="surface/0"),
                "invalid-layer-click",port);
        require(!item["action"].p||field.endpoint=="sensor/imu","invalid-layer-activation",port);
        require(!item["direction"].p||item["direction"].get<string>(),"invalid-layer-direction",port);
        auto direction=item["direction"].str("any");
        const auto low=bounded(item,"threshold",20,1,100);
        c.low=low/100.;
        c.high=bounded(item,"max",100,low,100)/100.;
        if(direction=="positive"||direction=="negative"){
            require(field.type==Type::Axis,"invalid-layer-direction",port);
            c.sign=direction=="positive"?1:-1;
        }else if(direction!="any"){
            require(field.type==Type::Signal&&!t.endpoint.starts_with("sensor/")&&
                    !t.endpoint.starts_with("surface/")&&sectors.contains(direction),
                    "invalid-layer-direction",port);
            c.sector=sectors.at(direction);
        }
        if(t.endpoint=="surface/0"){
            if(item["click"].flag())c.source.contact=false;
            else c.signal=Signal::Contact;
        }else if(t.endpoint=="sensor/imu"){
            c.signal=Signal::Reports;
            if(item["action"].p){
                const string action=id(item["action"],"layer.action");
                c.signal=Signal::Enabled;
                if(graph){
                    for(const auto& a:graph->actions)if(!a.layer&&a.id==action)
                        for(const auto& input:a.inputs)if(input.processor->channel.motion)
                            t.motion_owner=input.processor->owner;
                    require(!t.motion_owner.empty(),"missing-layer-gyro",action);
                }
            }
        }
    });
    require(enter&&(!latched||exit),"missing-layer-transition",layer.id);
}
}
