#include "core/execution/inputs.h"
#include "core/behavior/levels.h"

namespace mapper::core::execution {
using S=planning::Signal;
Inputs::Inputs(const Program& p):layers_(p),ownership_(p),filters_(p.processors.size()),detectors_(p.subscriptions.size()),
    channels_(p.timeline.channels),levels_(detectors_.size()),samples_(filters_.size()),values_(detectors_.size()){
    for(size_t i=0;i<filters_.size();++i)
        if(auto& motion=p.processors[i].motion){
            filters_[i]=std::make_unique<behavior::MotionPipeline>();
            filters_[i]->prepare(*motion,p.custom_filters.get());
        }
    for(size_t i=0;i<detectors_.size();++i)
        if(p.subscriptions[i].pose)detectors_[i].emplace();
}
void Inputs::disconnect(const Program& program){
    layers_.reset(program);
    // Preserve prepared processors. Stopping or reconnecting must not parse
    // code, consult the catalog or create a new interpreter on the input path.
    motion_until_=0;
    for(auto& p:filters_)if(p)p->disconnect();
    for(auto& d:detectors_)if(d)d.emplace();
    contacts_.clear();
    std::fill(channels_.begin(),channels_.end(),0);
    std::fill(levels_.begin(),levels_.end(),behavior::Signal{});
    std::fill(samples_.begin(),samples_.end(),Sample{});
    std::fill(values_.begin(),values_.end(),Value{});
}
void Inputs::reset_motion(MotionReset reason){
    motion_until_=0;
    for(size_t i=0;i<filters_.size();++i)if(filters_[i]){
        filters_[i]->reset_measurement();
        auto& motion=samples_[i].motion;
        const bool gate_open=reason==MotionReset::Gap&&motion.enabled;
        motion={};
        motion.enabled=gate_open;
        channels_[i]=0;
    }
    for(auto& detector:detectors_)if(detector){
        if(reason==MotionReset::Gap)detector->break_window();
        else detector.emplace();
    }
}
Time Inputs::deadline()const{
    Time due=motion_until_;
    for(const auto& d:detectors_)if(d&&d->deadline()&&(!due||d->deadline()<due))due=d->deadline();
    for(const auto& s:samples_)if(s.velocity_until&&(!due||s.velocity_until<due))due=s.velocity_until;
    return due;
}
void Inputs::observe(const Program& p,const behavior::Observation& f,double dt,Time now,bool gravity_available){
    for(const auto& [index,source]:p.dependencies)channels_[index]=source.engaged(f);
    for(size_t i=0;i<samples_.size();++i){
        auto& s=samples_[i];
        const auto& c=p.processors[i];
        if(!layers_.processing(Slot(i))&&(c.motion||c.touch||c.stick)){
            if(c.motion&&s.motion.enabled)filters_[i]->disconnect();
            if(c.touch)contacts_.erase(Slot(i));
            channels_[i]=0;
            s={};
            continue;
        }
        if(c.motion){
            if(!gravity_available&&c.motion->needs_gravity())continue;
            auto m=filters_[i]->process(*c.motion,f,dt);
            if(m.fresh){
                ++s.advances;
                motion_until_=now<=UINT64_MAX-motion_gap?now+motion_gap:0;
            }
            // Key-only reports can close a gate but cannot synthesize a sample.
            if(!m.enabled||m.fresh)s.motion=m;
            else {s.motion.fresh=false;s.motion.seconds=0;}
            channels_[i]=s.motion.enabled&&(c.motion->mode==behavior::Motion::Mode::Raw?
                motion_until_!=0:s.motion.plane.length()>1e-8);
        }else if(c.touch){
            using Action=behavior::TouchInput::Action;
            const auto type=c.touch->action;
            if((f.controls_only&&type!=Action::Click&&type!=Action::Raw)||
               (!f.controls_only&&f.report_time&&s.surface_report==f.report_time)){
                // Multiple IMU measurements can be carried by one report.
                // Retain levels, never repeat a swipe or displacement.
                s.surface.displacement={};
                s.surface.directions=0;
            }else{
                ++s.advances;
                if(!f.controls_only)s.surface_report=f.report_time;
                s.surface=contacts_[Slot(i)].read(*c.touch,{f.fingers,f.report(),c.source.scalar(f)>0});
                // Only sampled velocities expire. Contacts, positions and physical
                // sticks remain held. The timeout uses session time, not IMU time.
                constexpr Time idle=100*behavior::ms;
                s.velocity_until=type==Action::Delta&&s.surface.v.length()>0&&now<=UINT64_MAX-idle
                    ?now+idle:0;
            }
            channels_[i]=s.surface.active()||s.surface.touching;
        }else{
            ++s.advances;
            if(c.stick)s.travel=c.stick->evaluate(c.source.pair(f));
            else if(c.type==behavior::Channel::Type::Key){
                channels_[i]=c.source.engaged(f);
                s.scalar=channels_[i];
            }else{
                s.scalar=c.source.scalar(f)*(c.negative_half?-1:1);
                channels_[i]=int(std::nearbyint(std::clamp(s.scalar,-1.,1.)*10000));
            }
        }
    }
}
void Inputs::update(const Program& p,Time now,const behavior::Observation* f,double dt,
                    behavior::DigitalRuntime& timeline,behavior::Sink& sink,bool gravity_available){
    // A fresh sample wins a tie. Button reports and duplicate measurements
    // never renew motion. Preserve the gate, physical controls and contacts.
    const bool expired=motion_until_&&now>=motion_until_&&!(f&&f->motion);
    if(expired)reset_motion(MotionReset::Gap);
    if(f)layers_.update(p,*f);
    if(f)observe(p,*f,dt,now,gravity_available);
    else for(auto& s:samples_){s.motion.fresh=false;s.motion.seconds=0;}
    bool gravity_lost=false,velocity_expired=false;
    for(size_t i=0;i<samples_.size();++i){
        auto& s=samples_[i];
        // A timeout can arrive without a new frame. Release only the affected
        // channels through the ordinary timeline, retaining unrelated inputs.
        if(!gravity_available&&filters_[i]&&p.processors[i].motion->needs_gravity()&&
           (s.motion.enabled||channels_[i])){
            filters_[i]->reset_measurement();
            s.motion={};
            channels_[i]=0;
            gravity_lost=true;
        }
        if(s.velocity_until&&s.velocity_until<=now){
            s.velocity_until=0;
            s.surface.v={};
            s.surface.displacement={};
            velocity_expired=true;
        }
    }
    bool changed=velocity_expired||gravity_lost||expired;
    for(size_t i=0;i<levels_.size();++i){
        const auto& sub=p.subscriptions[i];
        const auto& rule=p.timeline.inputs[i];
        const auto& s=samples_[sub.processor];
        auto& level=levels_[i];
        if(!layers_.enabled().empty()&&!layers_.enabled()[rule.action]){
            if(sub.pose)detectors_[i].emplace();
            level={};
            continue;
        }
        if(sub.pose){
            auto& state=*detectors_[i];
            const auto& m=s.motion;
            if(!m.enabled&&state.ready())state={};
            state.expire(now);
            if(m.fresh&&m.seconds>0){
                std::array<float,3> rates{};
                for(int j=0;j<3;j++)rates[j]=float(m.shaped[j]*geometry::rad);
                state.advance(*sub.pose,rates,m.seconds,now);
            }
            changed|=channels_[rule.channel]!=int(state.output());
            channels_[rule.channel]=state.output();
            level=behavior::button_level(-1);
        }else if(sub.swipe_mask){
            // Pulses describe this report, not a level carried to the next
            // deadline when an unrelated pose subscription expires.
            channels_[rule.channel]=f&&(s.surface.directions&sub.swipe_mask);
            level=behavior::button_level(-1);
        }else if(f||(velocity_expired&&sub.type==S::Delta)||((gravity_lost||expired)&&sub.type==S::AngularRate)){
            const auto& c=p.processors[sub.processor];
            switch(sub.type){
            case S::Contacts:level=s.surface;break;
            case S::TouchVector:case S::Position:case S::Delta:{
                const auto v=geometry::unit_disk(s.surface.v);
                const auto hit=sub.regions.evaluate(v);
                const bool retained=level.touching;
                level=s.surface;
                level.v={v.x*hit.gain,v.y*hit.gain};
                level.directions=hit.directions;
                if(sub.restrict_contact&&!hit.gain){
                    level.touching&=retained&&v.length()<1e-8;
                    level.displacement={};
                }
                channels_[rule.channel]=level.active();
                break;
            }
            case S::TouchButton:
            case S::Button:case S::Direction:
                // The recognizer owns the lifetime. A release pulse, for
                // example, must never re-read the physical button's level.
                level=behavior::button_level(c.direction);
                break;
            case S::Vector:{
                const auto hit=sub.regions.evaluate(s.travel.position,c.stick->end_stop);
                const auto v=s.travel.output;
                level={{v.x*hit.gain,v.y*hit.gain},hit.directions};
                channels_[rule.channel]=level.active();
                break;
            }
            case S::Scalar:level={{behavior::range_level(rule,s.scalar),0}};break;
            case S::AngularRate:level={s.motion.plane,0,true};break;
            case S::SixAxis:level={{},0,false,true};break;
            default:throw std::logic_error("unsupported subscription");
            }
        }
    }
    ownership_.resolve(p,layers_.enabled(),channels_,timeline);
    timeline.select(ownership_.actions(),ownership_.inputs());
    if(f||changed)timeline.sample(now,channels_,sink);
    else timeline.advance(now,sink);
    auto recognized=timeline.recognized();
    for(size_t i=0;i<values_.size();++i){
        const bool was=values_[i].active,on=recognized[i]!=0;
        values_[i]={on,on&&!was,was&&!on,(on||(ownership_.accepted(i)&&levels_[i].touching))?levels_[i]:behavior::Signal{}};
    }
}
}
