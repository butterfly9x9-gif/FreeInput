#include "core/mapping/advanced_buttons.h"
#include <algorithm>
#include <stdexcept>

namespace mapper::core {
namespace {
using Action=button_behavior::Action;
bool digital_source(const SourceReference& r) {return r.kind==SourceKind::Button || (r.kind==SourceKind::Hat && (r.hat_mask==1||r.hat_mask==2||r.hat_mask==4||r.hat_mask==8));}
bool same_control(const SourceReference& a,const SourceReference& b) {
    return a.kind==b.kind && a.hat_mask==b.hat_mask && a.hid==b.hid && (a.hid || a.channel==b.channel);
}
bool same_timing(const button_behavior::Config& a,const button_behavior::Config& b) {
    return a.arbitration==b.arbitration && a.hold_ns==b.hold_ns &&
        a.double_ns==b.double_ns && a.chord_ns==b.chord_ns;
}
constexpr std::uint64_t pulse_ns=1'000'000; // finite output edge pair, not an input polling clock
}
void AdvancedButtons::validate(const BasicProfile& p) {
    for(const auto& b:p.bindings)if(b.button_behavior) {
        const auto& c=*b.button_behavior;c.timing.validate();
        if(c.chord_rule){c.chord_rule->validate();if(c.action!=Action::Chord)throw std::invalid_argument("chord rule requires chord action");}
        if(!c.chord_rule&&c.action==Action::Chord&&c.timing.arbitration==button_behavior::Arbitration::Exclusive) {
            auto contains=[&](const SourceReference& ref){
                return same_control(b.source,ref)||std::any_of(c.chord.begin(),c.chord.end(),
                    [&](const auto& member){return same_control(member,ref);});
            };
            for(const auto& other:p.bindings)if(other.id!=b.id&&other.source.overlaps(b.source)&&other.button_behavior) {
                const auto& o=*other.button_behavior;if(o.chord_rule)continue;
                if(contains(other.source)&&o.timing.arbitration==button_behavior::Arbitration::Exclusive&&!same_timing(c.timing,o.timing))
                    throw std::invalid_argument("exclusive chord participants require the same timing contract");
                if(o.action!=Action::Chord||o.timing.arbitration!=button_behavior::Arbitration::Exclusive)continue;
                const bool overlap=contains(other.source)||std::any_of(o.chord.begin(),o.chord.end(),contains);
                const bool same_set=c.chord.size()==o.chord.size()&&contains(other.source)&&
                    std::all_of(o.chord.begin(),o.chord.end(),contains);
                if(overlap&&!same_set)
                    throw std::invalid_argument("overlapping exclusive chord groups are ambiguous; use independent actions or distinct groups");
            }
        }
        if(c.action==Action::Hold&&c.timing.arbitration==button_behavior::Arbitration::Exclusive) {
            for(const auto& owner:p.bindings)if(owner.button_behavior&&owner.source.overlaps(b.source)&&
                !owner.button_behavior->chord_rule&&owner.button_behavior->action==Action::Chord&&
                owner.button_behavior->timing.arbitration==button_behavior::Arbitration::Exclusive&&
                (same_control(owner.source,b.source)||std::any_of(owner.button_behavior->chord.begin(),owner.button_behavior->chord.end(),
                    [&](const auto& member){return same_control(member,b.source);}))&&
                c.timing.hold_ns<=owner.button_behavior->timing.chord_ns)
                throw std::invalid_argument("exclusive hold threshold must exceed the participating chord window");
        }
        if(!digital_source(b.source) || b.condition.mode!=TemporalMode::Direct ||
           b.condition.layer || !b.condition.chord_buttons.empty() ||
           (!b.camera_action && !b.target.hat_mask && b.target.kind!=TargetKind::Button && b.target.kind!=TargetKind::Keyboard &&
            b.target.kind!=TargetKind::MouseButton && b.target.kind!=TargetKind::MouseWheel && b.target.kind!=TargetKind::Action))
            throw std::invalid_argument("advanced button requires unconditional digital button binding");
        if(c.action<Action::Press || c.action>Action::Chord ||
           (c.action==Action::Chord)!=!c.chord.empty())
            throw std::invalid_argument("invalid advanced button action/chord members");
        for(std::size_t i=0;i<c.chord.size();++i) {
            const auto& member=c.chord[i];
            if(!digital_source(member) || member.device || member.identity || member.instance || same_control(member,b.source))
                throw std::invalid_argument("chord members must be distinct controls of the same source instance");
            for(std::size_t j=0;j<i;++j)if(same_control(member,c.chord[j]))
                throw std::invalid_argument("duplicate chord member");
        }
        for(const auto& other:p.bindings)if(!c.chord_rule && !(other.button_behavior&&other.button_behavior->chord_rule) && other.id!=b.id && b.source.overlaps(other.source) && same_control(b.source,other.source)) {
            if(!other.button_behavior || !same_timing(c.timing,other.button_behavior->timing))
                throw std::invalid_argument("one physical control requires one advanced arbitration/timing contract");
            if(c.action==Action::Chord && other.button_behavior->action==Action::Chord) {
                const auto& members=other.button_behavior->chord;
                if(c.chord.size()!=members.size() || std::any_of(c.chord.begin(),c.chord.end(),[&](const auto& member){
                    return std::none_of(members.begin(),members.end(),[&](const auto& r){return same_control(r,member);});}))
                    throw std::invalid_argument("one control may declare only one chord group");
            }
        }
    }
}
void AdvancedButtons::update(const BasicProfile& p,const SourceState& s,const SourceKey& key,std::uint64_t now) {
    auto& state=sources_[key];
    if(!state.initialized) {
        state.initialized=true;
        for(const auto& b:p.bindings)if(b.enabled && b.button_behavior && !b.button_behavior->chord_rule && b.source.matches(key)) {
            auto found=std::find_if(state.groups.begin(),state.groups.end(),[&](const auto& entry){return same_control(entry.second.source,b.source);});
            if(found==state.groups.end()) {
                Group group;group.source=b.source;
                auto config=b.button_behavior->timing;config.tap=config.double_click=config.hold=config.chord=false;
                for(const auto& other:p.bindings)if(other.enabled && other.button_behavior && !other.button_behavior->chord_rule && other.source.matches(key) && same_control(other.source,b.source)) {
                    const auto a=other.button_behavior->action;
                    group.activator_contract|=other.button_behavior->activator_contract;
                    group.actions.push_back({other.id,a});
                    if(a==Action::Press && other.button_behavior->interruptible)
                        group.regular_interruptible.emplace(other.id,*other.button_behavior->interruptible);
                    config.tap|=a==Action::Tap;config.double_click|=a==Action::Double;
                    config.hold|=a==Action::Hold;config.chord|=a==Action::Chord;
                    if(a==Action::Chord)group.chord=other.button_behavior->chord;
                }
                if(!group.regular_interruptible.empty()||group.activator_contract){
                    group.activator_contract=true;
                    config.arbitration=button_behavior::Arbitration::Exclusive;
                    config.double_held=true;
                }
                if(config.arbitration==button_behavior::Arbitration::Exclusive)
                    for(const auto& owner:p.bindings)if(owner.enabled&&owner.button_behavior&&owner.source.matches(key)&&
                        !owner.button_behavior->chord_rule && owner.button_behavior->action==Action::Chord &&
                        owner.button_behavior->timing.arbitration==button_behavior::Arbitration::Exclusive &&
                        std::any_of(owner.button_behavior->chord.begin(),owner.button_behavior->chord.end(),
                            [&](const auto& member){return same_control(member,b.source);}))config.chord=true;
                group.engine=button_behavior::Engine(config);
                const auto v=s.digital_channel(b.source);group.blocked=v.held&&!v.pressed;
                state.groups.emplace(b.id,std::move(group));
            }
        }
        for(const auto& b:p.bindings)if(b.enabled&&b.button_behavior&&b.button_behavior->chord_rule&&b.source.matches(key)) {
            const auto& c=*b.button_behavior;const auto v=s.digital_channel(b.source);
            state.chords.emplace(b.id,Chord{b.source,c.chord,*c.chord_rule,false,v.held&&!v.pressed,
                c.timing.arbitration==button_behavior::Arbitration::Exclusive,0});
            auto add=[&](const SourceReference& ref){if(std::none_of(state.tracks.begin(),state.tracks.end(),[&](const auto& t){return same_control(t.source,ref);}))state.tracks.push_back({ref});};
            add(b.source);for(const auto& member:c.chord)add(member);
        }
        for(const auto& [id,group]:state.groups) {
            auto add=[&](const SourceReference& control){
                if(std::none_of(state.tracks.begin(),state.tracks.end(),[&](const auto& t){return same_control(t.source,control);}))
                    state.tracks.push_back({control});
            };
            add(group.source);for(const auto& member:group.chord)add(member);
        }
    }
    for(auto& track:state.tracks) {
        const auto sample=s.digital_channel(track.source);track.valid=sample.valid;
        if(sample.valid && sample.held && !track.down && sample.pressed)track.pressed=now;
        if(!sample.valid || !sample.held)track.pressed.reset();
        track.down=sample.valid&&sample.held;
    }
    auto get=[&](const SourceReference& r)->const Track& {
        return *std::find_if(state.tracks.begin(),state.tracks.end(),[&](const auto& t){return same_control(t.source,r);});
    };
    for(auto& [id,group]:state.groups) {
        const auto& primary=get(group.source);
        group.physical_down=primary.valid&&primary.down;
        if(group.blocked) {if(!primary.down)group.blocked=false;else continue;}
        bool all=primary.down,any=primary.down,valid=primary.valid;
        bool timed=primary.pressed.has_value();
        auto earliest=primary.pressed.value_or(now),latest=earliest;
        for(const auto& r:group.chord) {
            const auto& member=get(r);all&=member.down;any|=member.down;valid&=member.valid;
            timed&=member.pressed.has_value();earliest=std::min(earliest,member.pressed.value_or(now));
            latest=std::max(latest,member.pressed.value_or(now));
        }
        const auto binding=std::find_if(p.bindings.begin(),p.bindings.end(),[&](const auto& b){return b.id==id;});
        const bool won=!group.chord.empty()&&!group.chord_consumed&&all&&timed&&valid &&
            latest-earliest<=binding->button_behavior->timing.chord_ns;
        if(won){group.chord_active=true;group.chord_consumed=true;}
        if(!all)group.chord_active=false;
        if(!any){group.chord_consumed=false;}
        if(group.pulse_until && now>=group.pulse_until){group.engine.finish_pulses();group.pulse_until=0;}
        group.engine.update(valid,primary.down,won,group.chord_active,now);
        const auto& out=group.engine.output();
        if(!group.pulse_until&&(out.release||out.tap||(out.double_click&&!group.activator_contract)||out.single))group.pulse_until=now>UINT64_MAX-pulse_ns?UINT64_MAX:now+pulse_ns;
    }
    for(auto& [id,chord]:state.chords) {
        const auto& primary=get(chord.source);
        if(chord.blocked){if(!primary.down)chord.blocked=false;else continue;}
        std::vector<chord_condition::Sample> members;
        for(const auto& ref:chord.members){const auto& t=get(ref);members.push_back({t.valid&&t.down,t.pressed});}
        const auto result=chord_condition::evaluate(chord.rule,{primary.valid&&primary.down,primary.pressed},members);
        if(result.active&&!chord.active)++chord.generation;
        chord.active=result.active;
        if(chord.active&&chord.exclusive)for(auto& [gid,group]:state.groups) {
            const bool participant=same_control(chord.source,group.source)||std::any_of(result.participants.begin(),result.participants.end(),[&](auto i){return same_control(chord.members[i],group.source);});
            const auto owner=std::find_if(p.bindings.begin(),p.bindings.end(),[&](const auto& b){return b.id==gid;});
            if(participant&&owner->button_behavior->timing.arbitration==button_behavior::Arbitration::Exclusive)group.engine.consume_cycle();
        }
    }
    // Chord wins as an atomic decision after all controls observed this frame.
    // It consumes participant single-key cycles until a fresh physical press.
    for(const auto& [id,group]:state.groups)if(group.chord_consumed) {
        const auto owner=std::find_if(p.bindings.begin(),p.bindings.end(),[&](const auto& b){return b.id==id;});
        if(owner->button_behavior->timing.arbitration!=button_behavior::Arbitration::Exclusive)continue;
        for(auto& [other_id,other]:state.groups)if(other_id!=id &&
            std::any_of(group.chord.begin(),group.chord.end(),[&](const auto& r){return same_control(r,other.source);})) {
            const auto binding=std::find_if(p.bindings.begin(),p.bindings.end(),[&](const auto& b){return b.id==other_id;});
            if(binding->button_behavior->timing.arbitration==button_behavior::Arbitration::Exclusive)other.engine.consume_cycle();
        }
    }
}
void AdvancedButtons::advance(std::uint64_t now) {
    for(auto& [key,state]:sources_)for(auto& [id,group]:state.groups) {
        if(group.pulse_until && now>=group.pulse_until){group.engine.finish_pulses();group.pulse_until=0;}
        group.engine.advance(now);
        const auto& out=group.engine.output();
        if(!group.pulse_until&&(out.release||out.tap||(out.double_click&&!group.activator_contract)||out.single))group.pulse_until=now>UINT64_MAX-pulse_ns?UINT64_MAX:now+pulse_ns;
    }
}
bool AdvancedButtons::allows(BindingId id,const SourceKey& key) const {
    const auto found=sources_.find(key);if(found==sources_.end())return false;
    if(const auto c=found->second.chords.find(id);c!=found->second.chords.end())return c->second.active&&!c->second.blocked;
    for(const auto& [gid,group]:found->second.groups)for(const auto& [binding,action]:group.actions)if(binding==id) {
        if(group.blocked)return false;
        const auto& out=group.engine.output();
        switch(action) {
        case Action::Press:{
            const auto policy=group.regular_interruptible.find(id);
            if(policy!=group.regular_interruptible.end()&&!policy->second)return group.physical_down;
            return out.press||out.single;
        }
        case Action::Release:return out.release;
        case Action::Tap:return out.tap;
        case Action::Double:return out.double_click;
        case Action::Hold:return out.hold;
        case Action::Chord:return out.chord;
        }
    }
    return false;
}
bool AdvancedButtons::synthetic(BindingId id,const SourceKey& key) const {
    const auto found=sources_.find(key);if(found==sources_.end())return false;
    for(const auto& [gid,group]:found->second.groups)for(const auto& [binding,action]:group.actions)if(binding==id) {
        if(group.blocked)return false;
        const auto& out=group.engine.output();
        switch(action) {
        case Action::Press:{
            const auto policy=group.regular_interruptible.find(id);
            if(policy!=group.regular_interruptible.end()&&!policy->second)return false;
            return out.single&&!out.press;
        }
        case Action::Release:return out.release;
        case Action::Tap:return out.tap;
        case Action::Double:return out.double_click&&!group.activator_contract;
        default:return false;
        }
    }
    return false;
}
std::uint64_t AdvancedButtons::generation(BindingId id,const SourceKey& key) const {
    const auto found=sources_.find(key);if(found==sources_.end())return 0;
    if(const auto c=found->second.chords.find(id);c!=found->second.chords.end())return c->second.generation;
    for(const auto& [gid,group]:found->second.groups)
        if(std::any_of(group.actions.begin(),group.actions.end(),[&](const auto& action){return action.first==id;}))
            return group.engine.generation();
    return 0;
}
std::optional<std::uint64_t> AdvancedButtons::next_deadline() const noexcept {
    std::optional<std::uint64_t> next;
    for(const auto& [key,state]:sources_)for(const auto& [id,group]:state.groups) {
        const auto d=group.engine.next_deadline();
        if(d&&(!next||*d<*next))next=d;
        if(group.pulse_until&&(!next||group.pulse_until<*next))next=group.pulse_until;
    }
    return next;
}
void AdvancedButtons::disable(BindingId id) {
    for(auto& [key,state]:sources_)if(auto c=state.chords.find(id);c!=state.chords.end()){c->second.active=false;c->second.blocked=true;}
    for(auto& [key,state]:sources_)for(auto& [gid,group]:state.groups)
        if(std::any_of(group.actions.begin(),group.actions.end(),[&](const auto& a){return a.first==id;})) {
            group.engine.reset();group.blocked=true;group.pulse_until=0;
        }
}
} // namespace mapper::core
