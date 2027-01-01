#include "core/behavior/signals.h"
#include "core/behavior/levels.h"

namespace mapper::core::behavior {
using std::clamp;
namespace {
Signal project(const geometry::Regions& regions,geometry::Regions::State& state,Vec position,Vec output,std::optional<double> end_stop={}){
    const auto hit=regions.evaluate(position,end_stop,&state);
    return {{output.x*hit.gain,output.y*hit.gain},hit.directions};
}
}

Signals::Signals(const ExecutionPlan& p):channels_(p.channels.size()),actions_(p.digital.actions),samples_(p.channels.size()){
    for(auto& c:p.channels)ranges_.push_back(c.regions.make_state());
}
void Signals::set(Slot i,const Channel& c,Signal v){
    channels_[i]=v;
    using Type=Channel::Type;
    samples_[i]=c.type==Type::Key?v.v.length()>=.5:c.type==Type::Signal?v.active():
        int(std::nearbyint(clamp(v.v.x,-1.,1.)*10000));
}
std::span<const int> Signals::observe(const ExecutionPlan& p,Time now,const Observation* f,std::span<const int> manual,double elapsed){
    interval=report_interval=0;
    if(!manual.empty()){
        if(manual.size()!=samples_.size())throw std::invalid_argument("channel count");
        if(due_)*this=Signals(p);
        interval=report_interval=elapsed;
        for(Slot i=0;i<channels_.size();++i){
            const auto& c=p.channels[i];
            unsigned bits=!manual[i]?0:c.direction>=0?1u<<c.direction:c.source.kind==Source::Kind::Stick?manual[i]<0?8:2:0;
            set(i,c,{{manual[i]/(c.type==Channel::Type::Key?1.:10000.),0},bits});
        }
    }else if(f){
        report_interval=reports_.observe(*f);
        if(f->motion){
            if(imu_.last&&imu_.segment!=f->segment)motion_.clear();
            interval=imu_.observe(*f);
        }
        due_=0;
        for(Slot i=0;i<channels_.size();++i){
            const auto& c=p.channels[i];
            if(c.motion){
                auto& state=motion_[i];
                if(auto value=state.update(*c.motion,*f,interval,now))set(i,c,*value);
                due_=earlier(due_,state.deadline);
            }else if(c.stick){
                auto travel=c.stick->evaluate(c.source.pair(*f));
                set(i,c,project(c.regions,ranges_[i],travel.position,travel.output,c.stick->end_stop));
            }else if(c.touch){
                auto t=*c.touch;
                using A=TouchInput::Action;
                const auto direction=1u<<(unsigned(t.direction)%8);
                t.active_directions|=direction;
                const auto owner=touch_[i].owner;
                auto signal=touch_[i].read(t,{f->fingers,f->report(),c.source.scalar(*f)>0});
                if(owner!=touch_[i].owner)ranges_[i].reset();
                if(t.action==A::Swipe){
                    signal.pressed=t.free?signal.directions!=0:(signal.directions&direction)!=0;
                    signal.directions=0;
                }else if(t.action==A::Stick||t.action==A::Delta||t.action==A::Position){
                    const bool delta=t.action==A::Delta;
                    auto point=geometry::unit_disk(delta?signal.displacement:signal.v);
                    auto hit=project(c.regions,ranges_[i],point,point);
                    signal.v=delta&&hit.active()?signal.displacement:hit.v;
                    signal.directions=hit.directions;
                    if(!c.regions.empty()&&!hit.active())signal.touching=false;
                }
                set(i,c,signal);
            }else{
                double v=c.type==Channel::Type::Key?double(c.source.engaged(*f)):c.source.scalar(*f);
                if(c.negative_half)v=-v;
                if(v&&c.direction>=0){
                    set(i,c,button_level(c.direction));
                }else set(i,c,{{v,0}});
            }
        }
    }else{
        if(!due_||now<due_)return {};
        due_=0;
        // Timer-only posture samples must not replay a completed swipe.
        for(auto& [i,state]:touch_)if(p.channels[i].touch->action==TouchInput::Action::Swipe)
            set(i,p.channels[i],{});
        for(auto& [i,state]:motion_)if(state.deadline){
            set(i,p.channels[i],state.expire(now));
            due_=earlier(due_,state.deadline);
        }
    }
    return samples_;
}
std::span<const ActionSignal> Signals::combine(const ExecutionPlan& p,std::span<const unsigned char> active){
    std::fill(actions_.begin(),actions_.end(),ActionSignal{});
    for(Slot i=0;i<active.size();++i){
        const auto& rule=p.digital.inputs[i];
        auto v=channels_[rule.channel];
        auto& a=actions_[rule.action];
        a.control.touching|=v.touching;
        if(!active[i])continue;
        if(rule.gesture==Gesture::Range){
            v={{range_level(rule,v.v.x),0}};
        }
        a.include(v);
    }
    return actions_;
}
}
