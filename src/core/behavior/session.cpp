#include "core/behavior/session.h"
#include "core/mapping/relative_counts.h"
namespace mapper::core::behavior {
using Kind=Route::Kind;
Session::Session(ExecutionPlan p,GestureVisibility& visibility):plan_(std::move(p)),visibility_(visibility),timeline_(plan_.digital),signals_(plan_),
    states_(plan_.routes.size()),direct_(plan_.ports),wanted_(plan_.ports),held_(plan_.ports){
    if(plan_.channels.size()!=plan_.digital.channels||plan_.routes.size()!=plan_.digital.targets||plan_.mouse>=plan_.ports)
        throw std::invalid_argument("plan size");
    for(auto& r:plan_.routes){
        if(r.port>=plan_.ports||(r.kind!=Kind::Digital&&r.action>=plan_.digital.actions))throw std::invalid_argument("route index");
        if(r.kind==Kind::Motion||r.kind==Kind::Analog)vectors_.try_emplace(r.port);
        if(r.kind==Kind::Touch)surfaces_.try_emplace(r.port);
        if(r.kind==Kind::Keys)for(auto k:r.keys)if(k>=plan_.ports)throw std::invalid_argument("direction key");
    }
}
Time Session::next_rule()const{return earlier(timeline_.deadline().value_or(0),signals_.deadline());}
Time Session::deadline()const{
    Time delay=(velocity_.x||velocity_.y)?4*ms:0;
    for(const auto& state:states_)if(state.turn)if(auto left=state.turn->remaining(last_))
        delay=std::min(delay?delay:4*ms,left);
    return earlier(next_rule(),delay&&last_<=UINT64_MAX-delay?last_+delay:0);
}
void Session::completed(Time at,Slot target){
    const auto& route=plan_.routes[target];
    const bool contact=route.kind==Kind::Touch&&(route.surface==Route::Surface::Click||
        route.surface==Route::Surface::Fixed);
    if(route.kind==Kind::Digital||contact||(route.kind==Kind::Analog&&route.is<FixedTravel>()))
        visibility_.retain(at,target);
}
void Session::emit(Event e){
    auto& r=plan_.routes[e.target];
    if(r.kind!=Kind::Digital){
        auto& state=states_[e.target];
        state.active=e.down;
        state.edge|=e.down;
    }else if(e.notches)changes_.push_back({e.at,r.port,false,e.notches});
    else direct_[r.port]=e.down;
}
std::span<const Change> Session::step(Time now,const Observation* f,std::span<const int> manual,bool stop){
    if(now<last_)throw std::invalid_argument("input time regression");
    changes_.clear();
    if(!stop)for(Time due=next_rule();due&&due<now;due=next_rule())process(due,nullptr,{},false);
    process(now,f,manual,stop);
    return changes_;
}
void Session::process(Time now,const Observation* f,std::span<const int> manual,bool stop){
    const auto elapsed=std::min(.05,(now-last_)/1e9);
    const bool fresh=f||!manual.empty();
    last_=now;
    if(stop)timeline_.disconnect(now,*this);
    else{
        if(f){
            // Keep only values needed across timer wakes, never borrowed spans.
            frame_.gyro=f->gyro;frame_.accel=f->accel;
            frame_.measurement=f->measurement;frame_.segment=f->segment;
            fingers_.assign(f->fingers.begin(),f->fingers.end());
        }
        auto values=signals_.observe(plan_,now,f,manual,elapsed);
        if(values.empty())timeline_.advance(now,*this);else timeline_.sample(now,values,*this);
    }
    auto actions=signals_.combine(plan_,timeline_.recognized());
    wanted_=direct_;
    for(auto& [_,mix]:vectors_)mix={};
    for(auto& [_,surface]:surfaces_)surface.begin();
    counts_.x+=velocity_.x*elapsed;
    counts_.y+=velocity_.y*elapsed;
    velocity_={};
    for(Slot i=0;i<states_.size();i++){
        const auto& r=plan_.routes[i];
        const bool retained=!stop&&visibility_.retained(i);
        if(r.kind==Kind::Digital){
            if(retained)wanted_[r.port]=true;
            continue;
        }
        auto& state=states_[i];
        const auto& action=actions[r.action];
        const auto& s=action.control;
        const bool contact=r.kind==Kind::Touch&&r.surface==Route::Surface::Relative&&s.touching;
        if(stop||(!state.active&&!retained&&!contact)){
            if(state.was_active&&(r.kind==Kind::Analog||r.kind==Kind::Motion)){
                vectors_.at(r.port).offer({now,r.port,false});
            }
            if(stop)state=RouteState{};
            else {
                state.edge=state.was_active=false;
                counts_.x+=state.release_direction(now);
                state.previous.reset();
            }
            continue;
        }
        switch(r.kind){
        case Kind::Touch:state.touch(i,r,surfaces_.at(r.port),s,fingers_,fresh);break;
        case Kind::Keys:for(int k=0;k<4;k++)if(s.directions&(1<<k))wanted_[r.keys[k]]=1;break;
        case Kind::Mouse:{
            auto sample=action;
            if(r.is<MouseView>()&&s.touching){
                // The legacy plan flattened relative increments into the control lane.
                sample.include_turns(s.v);
                sample.control.v={};
            }
            auto v=state.mouse(r,sample,now,{fresh,signals_.interval,signals_.report_interval});
            auto& total=r.is<MouseSpeed>()?velocity_:counts_;
            total.x+=v.x;total.y+=v.y;
            break;
        }
        default:{
            // Raw passthrough and angular rates follow the IMU clock. A
            // normalized command is sampled on physical reports, never timers.
            const bool sensor=r.raw||action.rate.angular;
            if(r.kind==Kind::Motion&&(!fresh||(sensor&&(!f||!f->motion)))){
                // A key-only report must not inject a synthetic measurement
                // between two packets of an active native six-axis stream.
                if(r.raw)vectors_.at(r.port).reserve_native();
                break;
            }
            auto v=state.pad(r,action,frame_,now,sensor?signals_.interval:signals_.report_interval);
            vectors_.at(r.port).offer(v,r.raw);
            break;
        }}
        state.was_active=true;state.edge=false;
    }
    for(auto& [port,surface]:surfaces_)surface.finish(port,now,changes_);
    if(stop){counts_={};frame_={};fingers_.clear();signals_=Signals(plan_);}
    Vec delta{take_whole_counts(counts_.x),take_whole_counts(counts_.y)};
    if(delta.x||delta.y)changes_.push_back({now,plan_.mouse,true,0,delta});
    for(Slot k=0;k<held_.size();++k)if(held_[k]!=wanted_[k])
        changes_.push_back({now,k,wanted_[k]!=0});
    held_.swap(wanted_);
    for(const auto& [_,mix]:vectors_)if(mix.value)changes_.push_back(*mix.value);
}
}
