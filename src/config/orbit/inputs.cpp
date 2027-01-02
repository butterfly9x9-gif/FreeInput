#include "config/orbit/readers.h"

namespace mapper::config::orbit {
namespace {
using plan::Operation;
using plan::Signal;
using Type=runtime::Channel::Type;
using G=runtime::Gesture;

std::vector<string> dependencies(const Catalog& catalog,const string& source,View fields){
    std::vector<string> result;
    std::set<string> seen;
    require(!fields.p||fields.get<Array>(),"invalid-members","members");
    for(View entry:fields.list()){
        auto port=id(entry,"members");
        auto field=catalog.resolve(port);
        require(port!=source&&seen.insert(field.endpoint).second,"invalid-member","members",port);
        result.push_back(field.endpoint);
    }
    return result;
}

}

void Inputs::subscribe(plan::Input& input,const string& port,View p){
    auto& rule=input.rule;
    auto trigger=p["trigger"].str("按下");
    rule.gesture=G::Press;
    if(trigger=="松开"){
        rule.gesture=G::Release;
        rule.duration=bounded(p,"releaseMs",100,10,2000)*runtime::ms;
    }else if(trigger=="双击"){
        rule.gesture=G::Double;
        rule.duration=bounded(p,"doubleMs",300,100,1500)*runtime::ms;
    }else if(trigger=="长按"){
        rule.gesture=G::Hold;
        rule.duration=bounded(p,"hold",400,100,1500)*runtime::ms;
    }else if(trigger=="组合键"){
        using namespace core::chord_condition;
        rule.gesture=G::Chord;
        rule.duration=bounded(p,"chordMs",80,1,2000)*runtime::ms;
        auto order=p["order"].str("held");
        require(order=="ordered"||order=="unordered"||order=="held","invalid-order","order");
        rule.chord.mode=order=="held"?Mode::Held:order=="ordered"?Mode::Ordered:Mode::Unordered;
        rule.chord.window_ns=order=="held"?0:rule.duration;
        rule.chord.match=p["any"].flag()?Match::Any:Match::All;
        input.members=dependencies(catalog,port,p["members"]);
        for(View member:p["members"].list()){
            member_labels.try_emplace(input.members.at(input.member_sources.size()),member.str());
            input.member_sources.push_back(catalog.layout.source(member.str()));
        }
        require(!input.members.empty(),"empty-chord","members");
    }else require(trigger=="按下","unknown-trigger","trigger",trigger);
}

void band(plan::Input& input,const string& port,View p,Type type){
    auto range=p["axisBand"];
    double lo,hi;
    if(range.p){
        require(range.list().size()==2&&range.at(0).get<json::Number>()&&range.at(1).get<json::Number>(),
                "invalid-range","axisBand");
        lo=range.at(0).num();hi=range.at(1).num();
    }else{
        auto threshold=bounded(p,"threshold",20,0,99);
        bool negative=port.ends_with("−");
        lo=negative?-100:threshold;
        hi=negative?-threshold:100;
    }
    require(lo>= (type==Type::Trigger?0:-100)&&lo<hi&&hi<=100,"invalid-range","axisBand");
    require(p["trigger"].str("按下")=="按下","gesture-on-axis","trigger");
    input.rule.gesture=G::Range;
    auto units=[](double value){return int(std::round(value*100));};
    input.rule.lower=units(lo);
    input.rule.upper=units(hi);
    require(input.rule.lower<input.rule.upper,"invalid-range","axisBand");
    if(auto hold=fields::hold_band(p["holdBand"])){
        require(hold->covers({lo,hi},type==Type::Trigger?0:-100,100),"invalid-range","holdBand");
        input.rule.hold=core::geometry::Band<int>{units(hold->lo),units(hold->hi)};
    }
}

core::geometry::Region region(View v){
    auto kind=v["kind"].str();
    require(kind=="whole"||kind=="sector"||kind=="inner"||kind=="outer"||kind=="ring",
            "unknown-region","stickRanges.kind",kind);
    core::geometry::Region r{kind=="sector",v["lo"].num(),v["hi"].num(100),
        v["start"].num(),v["width"].num(360),v["direction"].integer(-1)};
    require(r.lo>=0&&r.lo<r.hi&&r.hi<=100&&r.width>0&&r.width<=360&&r.direction>=-1&&r.direction<=7,
            "invalid-region","stickRanges");
    r.hold=fields::hold_band(v["holdBand"]);
    require(!r.hold||r.hold->covers({r.lo,r.hi},0,100),"invalid-region","holdBand");
    return r;
}

namespace {
Operation operation(const Field& field,View p,const string& declared){
    if(field.endpoint=="sensor/imu"){
        if(declared=="pose"||p["motion"]["mode"].str()=="姿态")return Operation::Posture;
        return Operation::Direct;
    }
    if(field.type==Type::Key)return Operation::Gestures;
    if(field.type==Type::Trigger||field.type==Type::Axis)return Operation::Ranges;
    return Operation::Sectors;
}

string tag(Operation kind){
    switch(kind){
    case Operation::Gestures:return "gestures";
    case Operation::Ranges:return "ranges";
    case Operation::Posture:return "pose";
    case Operation::Sectors:return "regions";
    default:return "direct";
    }
}

plan::Processor processor(const Catalog& catalog,const string& port,const Field& field,
                          const string& owner,Operation kind,View p){
    plan::Processor result{owner,field.endpoint,kind,{},field.members};
    auto& channel=result.channel;
    channel.type=field.type;
    channel.direction=fields::direction(port);
    channel.source=catalog.layout.source(port);
    channel.negative_half=field.type==Type::Axis&&port.ends_with("−");
    if(field.endpoint=="sensor/imu"){
        View m=p["motion"],gate=m["activation"];
        auto mode=m["mode"].str(kind==Operation::Posture?"姿态":"简单");
        require(mode=="姿态"||mode=="简单"||mode=="穿透"||mode=="四元数","unknown-motion","motion.mode",mode);
        require((mode=="姿态")== (kind==Operation::Posture),"instance-mode-conflict","motion.mode");
        result.dependencies=dependencies(catalog,port,gate["members"]);
        if(result.dependencies.empty()&&!gate["key"].str().empty()){
            auto key=gate["key"].str();
            require(key!=port,"invalid-member","activation.key");
            result.dependencies.push_back(catalog.resolve(key).endpoint);
        }
        auto motion=catalog.layout.motion(m);
        if(kind==Operation::Posture){
            // The old runtime returned before reading flat. Preserve the typed
            // stage for this instance without applying aim units to posture.
            motion.mode=runtime::Motion::Mode::Pose;
            motion.poses.clear();
            motion.space=fields::stage(m["stages"]["space"]);
            motion.flat=fields::stage(m["stages"]["flat"]);
        }
        if(!motion.space.custom.empty()||!motion.flat.custom.empty())channel.controls=catalog.layout.controls;
        channel.motion=std::make_shared<const runtime::Motion>(std::move(motion));
    }else if(field.type==Type::Signal){
        channel.stick=catalog.layout.stick(port,p,channel.source);
        if(p["stickShape"]["on"].flag(true)){
            channel.stick_scripts=fields::scripts(p["stickShape"],core::filters::Target::Stick);
            if(!channel.stick_scripts.empty())channel.controls=catalog.layout.controls;
        }
    }
    return result;
}

void legacy_slots(const string& key,Operation kind,View settings,std::vector<std::pair<string,View>>& slots){
    if(kind==Operation::Posture){
        for(auto& [direction,value]:settings["motion"]["gestures"].object())slots.emplace_back(direction,value);
    }else if(kind==Operation::Sectors&&settings["stickRanges"].p){
        size_t ordinal=0;
        for(View r:settings["stickRanges"].list()){
            string slot=r["id"].str();
            if(slot.empty()&&r["batch"].p&&r["direction"].p)
                slot=identity({r["batch"].str(),std::to_string(r["direction"].integer())});
            if(slot.empty())slot="legacy-range-"+std::to_string(ordinal);
            slots.emplace_back(slot,r);
            ++ordinal;
        }
    }else{
        string slot;
        if(kind==Operation::Gestures){
            static const std::map<string,string> gestures{{"按下","press"},{"长按","hold"},{"双击","double"},
                {"组合键","chord"},{"松开","release"}};
            auto trigger=settings["trigger"].str("按下");
            require(gestures.contains(trigger),"unknown-trigger",key,trigger);
            slot=gestures.at(trigger);
        }else if(kind!=Operation::Direct)slot=kind==Operation::Ranges?"band":"whole";
        slots.emplace_back(slot,settings);
    }
    require(!slots.empty(),"missing-slot",key);
}
}

Value port_settings(View params,View instance){
    Object result=params.object();
    result.erase("bindingId");
    if(params["instanceId"].p){
        const auto ref=id(params["instanceId"],"instanceId");
        require(instance.get<Object>(),"missing-instance",ref);
        Object definition,slots;
        for(const auto* field:{"kind","endpoint","common"})
            if(auto value=instance[field];value.p)definition[field]=*value.p;
        for(View item:params["slotIds"].list()){
            const auto slot=id(item,"slotIds");
            auto local=instance["slots"][slot];
            require(local.get<Object>(),"missing-slot",ref,slot);
            slots.emplace(slot,*local.p);
        }
        require(!slots.empty(),"empty-slot-selection",ref);
        definition["slots"]=Value{std::move(slots)};
        result["operationTemplate"]=Value{std::move(definition)};
    }
    return Value{std::move(result)};
}

void Inputs::read(plan::Action& action,const string& port,View p,const string& key,
                  std::vector<Issue>& warnings,Value* effective){
    auto field=catalog.resolve(port);
    if(field.endpoint=="surface/0")return surface(action,port,p,key,effective);
    const auto ref=p["instanceId"].p?id(p["instanceId"],key+".instanceId"):string{};
    View instance=instances[ref];
    View common=ref.empty()?p:instance["common"];
    if(!ref.empty()){
        require(instance.get<Object>(),"missing-instance",key,ref);
        require(instance["endpoint"].str()==port,"wrong-endpoint",key,ref);
        require(!common.p||common.get<Object>(),"invalid-common",key,ref);
        require(p.object().size()==(p["bindingId"].p?3:2),"ambiguous-parameters",key,ref);
    }
    auto declared=instance["kind"].str();
    if(ref.empty())require(!p["slotIds"].p,"missing-instance",key);
    if(!ref.empty()){
        require(!common["motion"]["gestures"].p&&!common["axisBand"].p&&!common["holdBand"].p&&!common["stickRanges"].p&&
                !common["trigger"].p,"local-in-common",key,ref);
    }
    if(field.type==Type::Signal&&field.endpoint.starts_with("group/")&&(p["axisBand"].p||declared=="ranges"))
        field.type=Type::Axis;
    const auto kind=operation(field,common,declared);
    const bool direct=kind==Operation::Direct;
    const auto base=p["bindingId"].p?id(p["bindingId"],key):identity({action.id,"in",field.endpoint});
    const auto owner=direct?direct_owner(base):ref.empty()?"snapshot/"+base:"instance/"+ref;
    std::vector<std::pair<string,View>> slots;
    if(!ref.empty()){
        require(!direct&&declared==tag(kind),"invalid-instance-kind",key,declared);
        for(View selection:p["slotIds"].list()){
            auto slot=id(selection,"slotIds");
            View local=instance["slots"][slot];
            require(local.get<Object>(),"missing-slot",key,slot);
            slots.emplace_back(slot,local);
        }
        require(!slots.empty(),"missing-slot",key,ref);
    }else{
        legacy_slots(key,kind,p,slots);
        if(!direct)warnings.push_back({"isolated-legacy-instance",key,owner});
    }
    auto& node=shared[owner];
    if(!node||ref.empty()){
        node=std::make_shared<const plan::Processor>(processor(catalog,port,field,owner,kind,common));
    }
    if(sensors!=SensorCheck::Deferred&&node->channel.motion&&node->channel.motion->needs_gravity()&&
       !catalog.capable("accel")){
        require(sensors==SensorCheck::AllowPartial,"missing-sensor","controller.accel");
        warnings.push_back({"input-skipped","controller.accel",port});
        return;
    }
    if(effective)*effective=port_settings(p,instance);
    for(const auto& [slot,local]:slots){
        require(!local.p||local.get<Object>(),"invalid-slot",key,slot);
        if(!ref.empty()){
            require(!local["motion"].p&&!local["stickShape"].p&&!local["exclusive"].p&&
                    !local["stages"].p&&!local["activation"].p,"common-in-slot",key,slot);
        }
        plan::Input source{};
        source.binding=direct?base:identity({base,slot});
        source.slot=slot;
        source.processor=node;
        source.rule.gesture=G::Press;
        switch(kind){
        case Operation::Posture:{
            require(slot.size()==1&&slot[0]>='0'&&slot[0]<='5',"invalid-direction",key,slot);
            source.pose=fields::posture(unsigned(slot[0]-'0'),local);
            source.signal=Signal::Posture;
            break;
        }
        case Operation::Sectors:
            source.signal=Signal::Vector;
            if(local["kind"].p)source.region=region(local);
            else require(ref.empty()&&!p["stickRanges"].p,"missing-region",key,slot);
            break;
        case Operation::Ranges:
            source.signal=Signal::Scalar;
            band(source,port,local,field.type);
            break;
        case Operation::Gestures:
            require(!local["axisBand"].p&&!local["holdBand"].p,"axis-on-button",key);
            source.signal=node->channel.direction>=0?Signal::Direction:Signal::Button;
            subscribe(source,port,local);
            source.rule.exclusive=common["exclusive"].flag();
            break;
        case Operation::Direct:
            source.signal=node->channel.motion->mode==runtime::Motion::Mode::Raw?Signal::SixAxis:Signal::AngularRate;
            break;
        }
        action.inputs.push_back(std::move(source));
    }
}
}
