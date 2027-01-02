#include "core/execution/outputs.h"
#include "core/mapping/relative_counts.h"

namespace mapper::core::execution {
using Kind=behavior::Route::Kind;
Outputs::Outputs(const Program& p,behavior::GestureVisibility* sink):states_(p.destinations.size()),pads_(p.names.ports.size()),
    held_(pads_.size()),wanted_(pads_.size()),claimed_(pads_.size()),visibility_(sink){
    for(size_t i=0;i<states_.size();++i){
        const auto& r=p.destinations[i].route;
        if(r.kind==Kind::Touch)surfaces_.try_emplace(r.port);
        states_[i].pulse=r.kind==Kind::Digital||
            (r.kind==Kind::Touch&&(r.surface==behavior::Route::Surface::Click||r.surface==behavior::Route::Surface::Fixed))||(r.kind==Kind::Analog&&r.is<behavior::FixedTravel>());
    }
}
void Outputs::completed(Time t,Slot target){
    if(visibility_&&states_[target].pulse)visibility_->retain(t,target);
}

Time Outputs::pointer_delay(Time now)const{
    constexpr Time cadence=4*behavior::ms;
    Time delay=0;
    for(const auto& s:states_){
        if(!delay&&(s.value.velocity.x||s.value.velocity.y))delay=cadence;
        if(s.route.turn)if(auto left=s.route.turn->remaining(now))
            delay=std::min(delay?delay:cadence,left);
    }
    return delay;
}
void Outputs::begin(double seconds){
    for(auto& s:states_){
        // Integrate the previously held speed up to this edge, not the
        // newly sampled speed backwards over the preceding interval.
        const auto v=s.value.velocity;
        s.value={};
        s.value.counts={v.x*seconds,v.y*seconds};
    }
}
void Outputs::emit(behavior::Event e){
    auto& s=states_[e.target];
    if(e.notches)s.value.notches+=e.notches;
    else {s.route.active=e.down;s.route.edge|=e.down;}
}

void Outputs::compose(const Program& p,const Inputs& inputs,Time now,const behavior::Observation* f,
                      std::vector<behavior::Change>& changes){
    std::fill(wanted_.begin(),wanted_.end(),0);
    std::fill(pads_.begin(),pads_.end(),behavior::PortMix{});
    if(f)fingers_.assign(f->fingers.begin(),f->fingers.end());
    for(auto& [_,surface]:surfaces_)surface.begin();
    // Independent layers can become active together. Reserve an explicitly
    // owned sensor even when its synthesized value is zero or between reports.
    std::fill(claimed_.begin(),claimed_.end(),0);
    for(const auto& dest:p.destinations){
        const auto& r=dest.route;
        if(!r.fallback&&inputs.enabled(r.action)&&(r.kind==Kind::Motion||
           (r.kind==Kind::Touch&&r.surface!=behavior::Route::Surface::Click)))
            claimed_[r.port]=1;
    }
    std::optional<Slot> pointer;
    for(size_t i=0;i<states_.size();++i){
        const auto& d=p.destinations[i];
        const auto& r=d.route;
        const bool held=inputs.enabled(r.action)&&visibility_&&visibility_->retained(static_cast<Slot>(i));
        transform(states_[i],d,inputs,p,now,f,held,r.fallback&&claimed_[r.port]);
        const auto& v=states_[i].value;
        switch(r.kind){
        case Kind::Touch:break; // Composed per physical panel after all routes.
        case Kind::Digital:
            if(v.notches)changes.push_back({now,r.port,false,v.notches});
            else if(v.active)wanted_[r.port]=1;
            break;
        case Kind::Keys:
            for(int k=0;k<4;k++)if(v.directions&(1u<<k))wanted_[r.keys[k]]=1;
            break;
        case Kind::Mouse:
            pointer=r.port;
            residual_.x+=v.counts.x;residual_.y+=v.counts.y;
            break;
        case Kind::Analog:case Kind::Motion:
            if(v.pad)pads_[r.port].offer(*v.pad,r.raw&&v.active);
            else if(r.raw&&v.active&&!pads_[r.port].native)pads_[r.port].reserve_native();
            break;
        default:throw std::logic_error("unsupported output");
        }
    }
    for(auto& [port,surface]:surfaces_)surface.finish(port,now,changes);
    if(pointer){
        Vec v{take_whole_counts(residual_.x),take_whole_counts(residual_.y)};
        if(v.x||v.y)changes.push_back({now,*pointer,true,0,v});
    }
    for(Slot port=0;port<held_.size();++port){
        if(held_[port]!=wanted_[port])changes.push_back({now,port,wanted_[port]!=0});
        if(pads_[port].value)changes.push_back(*pads_[port].value);
    }
    held_.swap(wanted_);
}
void Outputs::stop(const Program& p,Time now,std::vector<behavior::Change>& changes){
    for(size_t i=0;i<states_.size();++i){
        const auto& r=p.destinations[i].route;
        if(states_[i].route.was_active&&(r.kind==Kind::Motion||r.kind==Kind::Analog))held_[r.port]=1;
    }
    for(Slot i=0;i<held_.size();++i)if(held_[i])changes.push_back({now,i,false});
    for(auto& [port,surface]:surfaces_){surface.begin();surface.finish(port,now,changes);}
    *this=Outputs(p,visibility_);
}
}
