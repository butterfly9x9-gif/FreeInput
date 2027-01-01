#include "core/behavior/digital.h"
#include <set>

namespace mapper::core::behavior {
namespace {
void require(bool condition, const char* why) {
    if (!condition) throw std::invalid_argument(why);
}
Time add(Time t, Time dt) {return dt>UINT64_MAX-t ? UINT64_MAX : t+dt;}
}

DigitalRuntime::DigitalRuntime(Plan plan,Purpose purpose):plan_(std::move(plan)) {
    const auto& p=plan_;
    require(p.channels<=4096 && p.targets<=4096 && p.actions<=4096 &&
            p.inputs.size()<=4096 && p.outputs.size()<=4096, "plan too large");
    std::vector<bool> inputs(p.actions),outputs(p.actions);
    std::vector<int> types(p.targets);
    std::set<std::pair<Slot,Slot>> destinations;
    for(const auto& out:p.outputs) {
        require(out.action<p.actions && out.target<p.targets && out.hz<=20 &&
                out.notches>=-12 && out.notches<=12 && !(out.notches && out.latch),"invalid output");
        require(destinations.emplace(out.action,out.target).second,"duplicate action target");
        auto& kind=types[out.target];
        const int type=out.notches?2:1;
        require(!kind || kind==type,"conflicting target kinds");
        kind=type;
        outputs[out.action]=true;
    }
    for(const auto& in:p.inputs) {
        require(in.action<p.actions && in.channel<p.channels && in.gesture<=Gesture::Pulse,"invalid input");
        inputs[in.action]=true;
        if(in.gesture==Gesture::Range)
            require(in.lower>=-10000 && in.upper<=10000 && in.lower<in.upper,"invalid axis range");
        if(in.hold)require(in.gesture==Gesture::Range&&in.hold->covers({in.lower,in.upper},-10000,10000),"invalid axis hold band");
        if(in.gesture==Gesture::Release || in.gesture==Gesture::Double || in.gesture==Gesture::Hold)
            require(in.duration>0 && in.duration<=10000*ms,"invalid gesture timing");
        if(in.gesture==Gesture::Chord){
            in.chord.validate();
            std::set<Slot> seen{in.channel};
            require(!in.members.empty(),"empty chord");
            for(auto channel:in.members)
                require(channel<p.channels && seen.insert(channel).second,"invalid chord member");
            members_.reserve(in.members.size());
        }
        button_behavior::Config cfg;
        for(const auto& peer:p.inputs)if(peer.channel==in.channel) {
            if(peer.gesture==Gesture::Press && peer.exclusive)
                cfg.arbitration=button_behavior::Arbitration::Exclusive;
            if(peer.gesture==Gesture::Double) {
                if(!cfg.double_click || peer.duration>cfg.double_ns)cfg.double_ns=peer.duration;
                cfg.double_click=true;
            }
            if(peer.gesture==Gesture::Hold) {
                if(!cfg.hold || peer.duration<cfg.hold_ns)cfg.hold_ns=peer.duration;
                cfg.hold=true;
            }
            if(peer.gesture==Gesture::Chord) {
                const auto window=std::max<Time>(1,peer.chord.window_ns);
                if(!cfg.chord || window>cfg.chord_ns)cfg.chord_ns=window;
                cfg.chord=true;
            }
        }
        if(in.gesture==Gesture::Hold) cfg.hold_ns=in.duration;
        if(in.gesture==Gesture::Double) cfg.double_ns=in.duration;
        recognizers_.emplace_back(cfg);
        // At a shared endpoint the interval starting here wins. Overlap
        // elsewhere is intentional and zero is always neutral.
        if(in.gesture==Gesture::Range)
            for(const auto& peer:p.inputs)
                if(peer.channel==in.channel && peer.gesture==Gesture::Range && peer.lower==in.upper)
                    recognizers_.back().include_upper=false;
    }
    const bool observation=purpose==Purpose::Observe;
    require(!observation||(!p.targets&&p.outputs.empty()),"an observer cannot own outputs");
    for(Slot i=0;i<p.actions;i++)require(inputs[i] && (observation||outputs[i]),"incomplete action");
    effects_=Effects(p.outputs.size(),p.targets);
    keys_.resize(p.channels);values_.resize(p.channels);chords_.resize(p.channels);
    recognized_.resize(p.inputs.size());
    actions_.resize(p.actions);completed_.resize(p.actions);
}

std::optional<Time> DigitalRuntime::deadline() const noexcept {
    std::optional<Time> result;
    auto take=[&](Time t){if(t>clock_ && (!result || t<*result))result=t;};
    for(const auto& r:recognizers_) {
        if(auto t=r.engine.next_deadline())take(*t);
        take(r.pulse_end);
    }
    take(effects_.deadline(clock_));
    return result;
}

void DigitalRuntime::drain(Time t,bool inclusive,Sink& sink) {
    require(t>=clock_,"out of order sample");
    while(auto next=deadline()){
        if(*next>t || (!inclusive && *next==t))break;
        step(*next,sink);
    }
}
void DigitalRuntime::advance(Time t,Sink& sink) {
    drain(t,true,sink);
    clock_=t;
}
void DigitalRuntime::sample(Time t,std::span<const int> values,Sink& sink) {
    require(values.size()==keys_.size(),"incorrect channel count");
    drain(t,false,sink);
    for(Slot i=0;i<keys_.size();i++){
        values_[i]=values[i];
        auto& key=keys_[i];
        const bool down=values[i]!=0;
        if(down && !key.down)key.pressed=t;
        if(!down)key.pressed.reset();
        key.down=down;
    }
    step(t,sink,true);
}
void DigitalRuntime::disconnect(Time t,Sink& sink) {
    require(t>=clock_,"out of order disconnect");
    effects_.release(t,sink);
    std::fill(recognized_.begin(),recognized_.end(),0);
    std::fill(keys_.begin(),keys_.end(),chord_condition::Sample{});
    std::fill(values_.begin(),values_.end(),0);
    for(auto& r:recognizers_){r.engine.reset();r.pulse_end=0;r.blocked=r.in_range=false;}
    clock_=t;
}

void DigitalRuntime::step(Time t,Sink& sink,bool sample) {
    clock_=t;
    recognize(t,sample);
    effects_.apply(t,plan_.outputs,actions_,completed_,sink,enabled_);
}

void DigitalRuntime::recognize(Time t,bool sample) {
    std::fill(actions_.begin(),actions_.end(),0);
    std::fill(completed_.begin(),completed_.end(),0);
    std::fill(chords_.begin(),chords_.end(),0);
    std::fill(recognized_.begin(),recognized_.end(),0);
    for(Slot i=0;i<plan_.inputs.size();++i){
        const auto& in=plan_.inputs[i];
        auto& state=recognizers_[i];
        if(!enabled(i)){
            state.engine.reset();
            state.pulse_end=0;
            state.in_range=false;
            state.blocked=keys_[in.channel].down&&in.gesture!=Gesture::Range&&!in.continuous;
            continue;
        }
        if(state.blocked||in.gesture!=Gesture::Chord)continue;
        members_.clear();
        for(auto index:in.members)members_.push_back(keys_[index]);
        if(chord_condition::evaluate(in.chord,keys_[in.channel],members_).active){
            chords_[in.channel]=1;
            recognized_[i]=1;
        }
    }
    for(Slot i=0;i<plan_.inputs.size();++i){
        const auto& in=plan_.inputs[i];
        auto& r=recognizers_[i];
        auto& on=recognized_[i];
        if(!enabled(i))continue;
        // A held button belongs to its original press cycle. A layer
        // transition must not turn its release into a fresh gesture.
        if(r.blocked){
            if(!keys_[in.channel].down)r.blocked=false;
            continue;
        }
        if(in.gesture==Gesture::Chord)continue;
        if(in.gesture==Gesture::Range){
            on=r.in_range=range_hit(i,values_[in.channel]);
            continue;
        }
        if(in.gesture==Gesture::Pulse){
            if(sample&&values_[in.channel]){
                completed_[in.action]=1;
                r.pulse_end=add(t,ms);
            }
            on=t<r.pulse_end;
            continue;
        }
        const bool chord=chords_[in.channel];
        r.engine.update(true,keys_[in.channel].down,chord,chord,t);
        const auto& g=r.engine.output();
        if(in.gesture==Gesture::Press && g.press)on=1;
        if(in.gesture==Gesture::Hold && g.hold)on=1;
        if(in.gesture==Gesture::Release && g.release)r.pulse_end=add(t,in.duration);
        if((in.gesture==Gesture::Double && g.double_click) || (in.gesture==Gesture::Press && g.single)){
            completed_[in.action]=1;
            r.pulse_end=add(t,ms); // recognition only, never the device hold time
        }
        on|=t<r.pulse_end;
        r.engine.finish_pulses();
    }

    // Combine input subscriptions before applying any output effect. Two
    // simultaneous sources for one action must toggle its target only once.
    for(Slot i=0;i<plan_.inputs.size();++i)
        actions_[plan_.inputs[i].action]|=recognized_[i];
}
} // namespace mapper::core::behavior
