#include "core/execution/inputs.h"
#include "core/behavior/levels.h"

namespace mapper::core::execution {
using S=planning::Signal;
Inputs::Inputs(const Program& p):layers_(p),ownership_(p),filters_(p.processors.size()),scripts_(filters_.size()),detectors_(p.subscriptions.size()),
    channels_(p.timeline.channels),levels_(detectors_.size()),samples_(filters_.size()),values_(detectors_.size()){
    for(const auto& sub:p.subscriptions)ranges_.push_back(sub.regions.make_state());
    watched_.resize(filters_.size());
    gates_.resize(filters_.size());
    std::map<std::string,Slot> areas;
    for(auto slot:p.watched_gates)watched_[slot]=1;
    for(size_t i=0;i<filters_.size();++i)
        if(auto& motion=p.processors[i].motion){
            filters_[i]=std::make_unique<behavior::MotionPipeline>();
            filters_[i]->prepare(*motion,p.custom_filters.get());
        }else if(p.processors[i].touch){
            const auto& touch=*p.processors[i].touch;
            Surface surface{Slot(i),{},{}};
            if(touch.action==behavior::TouchInput::Action::Swipe&&!touch.continuous){
                surface.cycle=areas.try_emplace(touch.area,Slot(areas.size())).first->second;
            }
            surfaces_.push_back(std::move(surface));
        }else if(auto& c=p.processors[i];c.stick&&!c.stick_scripts.empty()){
            scripts_[i]=std::make_unique<StickScripts>(c.stick_scripts,p.custom_filters.get());
        }
    swipe_cycles_.resize(areas.size());
    if(!areas.empty())directions_.resize(p.processors.size());
    for(size_t i=0;i<detectors_.size();++i)
        if(p.subscriptions[i].pose)detectors_[i].emplace();
}
void Inputs::disconnect(const Program& program){
    layers_.reset(program);
    sensor_until_=0;
    held_={};
    std::fill(gates_.begin(),gates_.end(),0);
    // Preserve prepared processors. Stopping or reconnecting must not parse
    // code, consult the catalog or create a new interpreter on the input path.
    motion_until_=0;
    for(auto& p:filters_)if(p)p->disconnect();
    for(auto& s:scripts_)if(s)s->reset();
    for(auto& d:detectors_)if(d)d.emplace();
    for(auto& surface:surfaces_)surface.tracker={};
    for(auto& cycle:swipe_cycles_)cycle={};
    for(auto& state:ranges_)state.reset();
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
    for(auto t:{sensor_until_,layers_.deadline()})if(t&&(!due||t<due))due=t;
    for(const auto& d:detectors_)if(d&&d->deadline()&&(!due||d->deadline()<due))due=d->deadline();
    for(const auto& s:samples_)if(s.velocity_until&&(!due||s.velocity_until<due))due=s.velocity_until;
    return due;
}
// Advance each typed area from physical reports only. Dormant subscriptions
// still see the held level (for release-before-repress) and consume one-shot
// gestures. A timer or a layer transition never creates a second landing.
void Inputs::sample_surfaces(const Program& p,const behavior::Observation* f,Time now){
    using Action=behavior::TouchInput::Action;
    if(f&&!f->controls_only&&!swipe_cycles_.empty()){
        for(auto& cycle:swipe_cycles_)cycle.observe(f->fingers);
        std::fill(directions_.begin(),directions_.end(),0);
        const auto enabled=layers_.enabled();
        for(size_t j=0;j<p.subscriptions.size();++j){
            const auto& sub=p.subscriptions[j];
            if(sub.swipe_mask&&(enabled.empty()||enabled[p.timeline.inputs[j].action]))
                directions_[sub.processor]|=sub.swipe_mask;
        }
    }
    for(auto& [i,contact,cycle]:surfaces_){
        const auto& c=p.processors[i];
        const auto type=c.touch->action;
        auto& s=samples_[i];
        s.surface.displacement={};
        s.surface.directions=0;
        if(!f)continue;
        if(f->controls_only&&type!=Action::Click&&type!=Action::Raw)continue;
        // Several IMU measurements may be delivered for one contact report.
        if(!f->controls_only&&f->report_time&&s.surface_report==f->report_time)continue;
        if(!f->controls_only)s.surface_report=f->report_time;
        ++s.advances;
        const auto owner=contact.owner;
        s.surface=contact.read(*c.touch,{f->fingers,f->report(),c.source.scalar(*f)>0,
            cycle?&swipe_cycles_[*cycle]:nullptr,cycle?directions_[i]:0});
        if(owner&&contact.owner!=owner)
            for(size_t j=0;j<p.subscriptions.size();++j)
                if(p.subscriptions[j].processor==i)ranges_[j].reset();
        // Only sampled velocities expire, using session time, not IMU time.
        constexpr Time idle=100*behavior::ms;
        s.velocity_until=type==Action::Delta&&s.surface.v.length()>0&&now<=UINT64_MAX-idle
            ?now+idle:0;
        channels_[i]=s.surface.active()||s.surface.touching;
    }
}
void Inputs::observe(const Program& p,const behavior::Observation& f,double dt,Time now,bool gravity_available,bool transition){
    if(!transition){
        for(const auto& [index,source]:p.dependencies)channels_[index]=source.engaged(f);
    }
    for(size_t i=0;i<samples_.size();++i){
        if(transition&&!layers_.transitioned(Slot(i)))continue;
        auto& s=samples_[i];
        const auto& c=p.processors[i];
        if(c.touch)continue;
        if(!layers_.processing(Slot(i))&&(c.motion||c.stick)){
            if(c.motion&&s.motion.enabled){
                if(watched_[i])filters_[i]->reset_measurement();
                else filters_[i]->disconnect();
            }
            if(scripts_[i])scripts_[i]->reset();
            channels_[i]=0;
            s={};
            continue;
        }
        if(c.motion){
            if(!gravity_available&&c.motion->needs_gravity())continue;
            const bool open=watched_[i]?gates_[i]!=0:filters_[i]->activation(*c.motion,f);
            auto m=filters_[i]->process_enabled(*c.motion,f,dt,c.controls?c.controls->read(f):filters::Controls{},open);
            if(m.fresh){
                ++s.advances;
                motion_until_=now<=UINT64_MAX-motion_gap?now+motion_gap:0;
            }
            // Key-only reports can close a gate but cannot synthesize a sample.
            if(!m.enabled||m.fresh)s.motion=m;
            else {s.motion.fresh=false;s.motion.seconds=0;}
            channels_[i]=s.motion.enabled&&(c.motion->mode==behavior::Motion::Mode::Raw?
                motion_until_!=0:s.motion.plane.length()>1e-8);
        }else{
            ++s.advances;
            if(c.stick){
                if(scripts_[i])s.travel=scripts_[i]->sample(c,f);
                else s.travel=c.stick->evaluate(c.source.pair(f));
            }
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
                    behavior::DigitalRuntime& timeline,behavior::Sink& sink,bool gravity_available,
                    std::optional<behavior::Cursor> cursor){
    // A fresh sample wins a tie. Button reports and duplicate measurements
    // never renew motion. Preserve the gate, physical controls and contacts.
    const bool expired=motion_until_&&now>=motion_until_&&!(f&&f->motion);
    if(expired)reset_motion(MotionReset::Gap);
    if(p.watches_sensor){
        if(f&&f->motion&&now<=UINT64_MAX-motion_gap)sensor_until_=now+motion_gap;
        else if(now>=sensor_until_)sensor_until_=0;
        for(auto i:p.watched_gates){
            const auto& config=*p.processors[i].motion;
            if(f)gates_[i]=filters_[i]->activation(config,*f);
            if(config.needs_gravity()&&!gravity_available)gates_[i]=0;
        }
    }
    const bool switched=layers_.update(p,now,f,sensor_until_!=0,gates_,cursor);
    sample_surfaces(p,f,now);
    if(f&&p.needs_snapshot)held_.store(*f);
    if(f)observe(p,*f,dt,now,gravity_available);
    else{
        for(auto& s:samples_){s.motion.fresh=false;s.motion.seconds=0;}
        if(switched)observe(p,held_.snapshot(),0,now,gravity_available,true);
    }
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
    bool changed=velocity_expired||gravity_lost||expired||switched;
    for(size_t i=0;i<levels_.size();++i){
        const auto& sub=p.subscriptions[i];
        const auto& rule=p.timeline.inputs[i];
        const auto& s=samples_[sub.processor];
        auto& level=levels_[i];
        if(!layers_.enabled().empty()&&!layers_.enabled()[rule.action]){
            if(sub.pose)detectors_[i].emplace();
            if(sub.pose||sub.swipe_mask)channels_[rule.channel]=0;
            ranges_[i].reset();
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
        }else if(f||switched||(velocity_expired&&sub.type==S::Delta)||((gravity_lost||expired)&&sub.type==S::AngularRate)){
            const auto& c=p.processors[sub.processor];
            switch(sub.type){
            case S::Contacts:level=s.surface;break;
            case S::TouchVector:case S::Position:case S::Delta:{
                const auto v=geometry::unit_disk(s.surface.v);
                const auto hit=sub.regions.evaluate(v,{},&ranges_[i]);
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
                const auto hit=sub.regions.evaluate(s.travel.position,c.stick->end_stop,&ranges_[i]);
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
        if(!ownership_.accepted(i))ranges_[i].reset();
        const bool was=values_[i].active,on=recognized[i]!=0;
        values_[i]={on,on&&!was,was&&!on,(on||(ownership_.accepted(i)&&levels_[i].touching))?levels_[i]:behavior::Signal{}};
    }
}
}
