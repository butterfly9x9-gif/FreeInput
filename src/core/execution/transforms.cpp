#include "core/execution/outputs.h"

namespace mapper::core::execution {
using C=planning::Conversion;
using Route=behavior::Route;
using behavior::ActionSignal;

std::optional<double> Outputs::ControlClock::sample(const behavior::Observation& f,Time now,Vec v){
    if(f.controls_only){
        if(arrival&&v.x==vector.x&&v.y==vector.y)return {};
    }else if(f.report_time&&report==f.report_time)return {};
    // Use the device interval only between consecutive hardware samples.
    // The first report starts its own clock, including after a manual trial.
    const auto elapsed=arrival?now-*arrival:0;
    const auto dt=f.controls_only?elapsed:!report?0:manual?elapsed:f.report()-*report;
    if(!f.controls_only)report=f.report();
    arrival=now;
    vector=v;
    manual=f.controls_only;
    if(manual&&!dt)return {};
    return dt/1e9;
}

// Compare only after converting to the target's units. Overlapping sectors
// do not multiply a displacement. A direction group unions the actual hits.
void Outputs::transform(State& state,const Destination& dest,const Inputs& inputs,const Program& p,
                        Time now,const behavior::Observation* f,bool retained){
    auto& s=state.route;
    auto& out=state.value;
    const auto& r=dest.route;
    // A resting finger keeps its contact ID. It has zero velocity and
    // cannot hold any sibling direction or analog destination open.
    const bool relative=r.kind==Route::Kind::Touch&&r.surface==Route::Surface::Relative;
    const bool contactHeld=relative&&std::any_of(dest.links.begin(),dest.links.end(),
        [&](auto link){return inputs.values()[link.input].level.touching;});
    out.active=s.active||retained||contactHeld;
    out.rising=s.edge;
    // A layer can take just the direction away while another lane (such
    // as angular rate) keeps the same destination active.
    if(state.direction_source&&!inputs.accepted(*state.direction_source)){
        s.turn.reset();
        state.direction_source.reset();
    }
    if(!out.active){
        if(s.was_active&&(r.kind==Route::Kind::Analog||r.kind==Route::Kind::Motion))
            out.pad=behavior::Change{now,r.port,false};
        // Centering a stick stops velocity without recentering virtual gravity.
        if(f&&r.kind==Route::Kind::Motion&&!r.raw)state.clock.sample(*f,now,{});
        s.edge=s.was_active=false;
        out.counts.x+=s.release_direction(now);
        s.previous.reset();
        return;
    }
    s.was_active=true;
    const auto previous_source=state.direction_source;
    ActionSignal turn,match,contact;
    double interval=0;
    for(auto link:dest.links){
        const auto& input=inputs.values()[link.input];
        if(!input.active&&!(relative&&input.level.touching))continue;
        const auto& level=input.level;
        const auto& sample=inputs.samples()[p.subscriptions[link.input].processor];
        switch(link.conversion){
        case C::Edge:case C::Hold:case C::Impulse:
        case C::Passthrough:case C::AbsolutePoint:case C::OffsetPoint:
            contact.include(level);
            break;
        case C::RelativeDelta:{
            auto delta=level;
            delta.v=level.displacement;
            contact.include(delta);
            break;
        }
        case C::FixedValue:
            // These consume the recognized event, held state or raw packet.
            break;
        case C::DirectionBits:out.directions|=level.directions;break;
        case C::Velocity:{
            auto v=r.project(level);
            if(behavior::stronger(v,out.velocity))out.velocity=v;
            break;
        }
        case C::DisplacementToTurn:turn.include_turns(level.displacement);break;
        case C::DirectionToTurn:
            if(behavior::stronger(level.v,turn.control.v))state.direction_source=link.input;
            turn.include(level);
            break;
        case C::Integrate:
            if(sample.motion.fresh){
                turn.include(level);
                interval=sample.motion.seconds;
            }
            break;
        case C::MatchSpace:
            match.include(level);
            if(level.angular)interval=sample.motion.seconds;
            break;
        case C::PressTravel:
        case C::Normalize:{
            ActionSignal a;
            if(link.conversion==C::PressTravel){
                // Use the destination's response curve and travel limit.
                // Signed projection belongs only to continuous inputs.
                const bool y=r.projection==Route::Projection::Y;
                const auto& travel=std::get<behavior::AxisTravel>(r.transfer);
                const auto full=std::copysign(1.,y?travel.y.scale:travel.x.scale);
                a.include(behavior::Signal{y?Vec{0,full}:Vec{full,0}});
            }else a.include(level);
            auto pad=s.pad(r,a,{},now,0);
            if(dest.scalar){
                const auto axis=r.projection==Route::Projection::Y?pad.value.y:pad.value.x;
                pad.value={std::max(0.,axis),0};
            }
            if(!out.pad||behavior::stronger(pad.value,out.pad->value))out.pad=pad;
            break;
        }
        default:throw std::logic_error("unsupported transfer");
        }
    }
    if(r.kind==Route::Kind::Touch){
        s.touch(Slot(&state-states_.data()),r,surfaces_.at(r.port),contact.control,fingers_,f!=nullptr);
    }else if(r.kind==Route::Kind::Mouse&&!r.is<behavior::MouseSpeed>()){
        behavior::MouseTick tick{f!=nullptr,interval};
        if(f&&state.direction_source){
            const auto dt=state.clock.sample(*f,now,turn.control.v);
            // A different winning direction is not a radial movement.
            if(previous_source==state.direction_source)tick.direction_seconds=dt.value_or(0.);
        }
        const auto delta=s.mouse(r,turn,now,tick);
        out.counts.x+=delta.x;
        out.counts.y+=delta.y;
    }else if(r.kind==Route::Kind::Analog&&r.is<behavior::FixedTravel>()){
        out.pad=s.pad(r,{}, {},now,0);
        if(dest.scalar)out.pad->value={std::max(0.,out.pad->value.x),0};
    }else if(r.kind==Route::Kind::Motion&&f){
        const bool sensor=r.raw||match.rate.angular;
        if(sensor){
            if(f->motion)out.pad=s.pad(r,match,*f,now,interval);
        }else if(auto dt=state.clock.sample(*f,now,match.control.v)){
            auto control=*f;
            control.imu_segment.reset();
            control.measurement=f->controls_only?now:f->report();
            out.pad=s.pad(r,match,control,now,*dt);
        }
    }
    s.edge=false;
}
}
