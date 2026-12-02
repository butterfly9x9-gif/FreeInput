#include "core/composition.h"
#include "core/mapping/basic_motion.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <tuple>

namespace mapper::core {
namespace {
bool event_target(TargetKind k) noexcept {
    return k == TargetKind::Keyboard || k == TargetKind::MouseButton || k == TargetKind::Action;
}
EventKind event_kind(TargetKind k) {
    switch(k) {
    case TargetKind::Keyboard: return EventKind::Keyboard;
    case TargetKind::MouseWheel: return EventKind::MouseWheel;
    case TargetKind::MouseButton: return EventKind::MouseButton;
    case TargetKind::Action: return EventKind::Action;
    default: throw std::invalid_argument("not a digital event target");
    }
}
bool wins(const MappingContribution& a,const MappingContribution& b) noexcept {
    if(a.priority!=b.priority)return a.priority>b.priority;
    if(a.binding!=b.binding)return a.binding<b.binding;
    return a.source<b.source;
}
}
bool OutputComposition::EventTarget::operator<(const EventTarget& other) const noexcept { return std::tie(kind, code) < std::tie(other.kind, other.code); }
void OutputComposition::swap(OutputComposition& other) noexcept {
    held_events_.swap(other.held_events_);
    held_wheels_.swap(other.held_wheels_);
    hid_known_.swap(other.hid_known_);
    std::swap(button_extent_,other.button_extent_); std::swap(axis_extent_,other.axis_extent_);
    std::swap(hat_extent_,other.hat_extent_);
}
UnifiedOutputFrame OutputComposition::compose(const BasicProfile& profile, const std::vector<MappingContribution>& contributions,
                                               std::uint64_t sequence, std::uint64_t timestamp) {
    UnifiedOutputFrame out;
    out.valid = true; out.sequence = sequence; out.source_timestamp_ns = timestamp;
    // Retain extents to explicitly publish zero for formerly active targets.
    auto extent = [&](const TargetReference& t) {
        if (t.hid) return;
        if (t.kind == TargetKind::Button) button_extent_ = std::max(button_extent_, t.channel + 1);
        if (t.kind == TargetKind::Axis) axis_extent_ = std::max(axis_extent_, t.channel + 1);
        if (t.kind == TargetKind::Hat) hat_extent_ = std::max(hat_extent_, t.channel + 1);
    };
    for (const auto& target : profile.compiled_targets) {
        extent(target);
        if (target.hid && !target.hid_relative) hid_known_.try_emplace({*target.hid,
            target.kind == TargetKind::Button ? HidOutputKind::Button :
            target.kind == TargetKind::Hat ? HidOutputKind::Hat :
            target.kind == TargetKind::Sensor ? HidOutputKind::Sensor : HidOutputKind::Axis},0);
    }
    const auto same_axis=[](const TargetReference& a,const TargetReference& b) {
        return a.kind==TargetKind::Axis && b.kind==TargetKind::Axis &&
            a.hid==b.hid && (!a.hid && a.channel==b.channel || a.hid.has_value());
    };
    const auto& stick_pairs=profile.compiled_axis_compositions;
    for(const auto& pair:stick_pairs) {
        for(const auto& axis:{pair.x,pair.y}) {
            extent(axis);
            if(axis.hid)hid_known_.try_emplace({*axis.hid,HidOutputKind::Axis},0);
        }
    }
    for(const auto& c:contributions)if(c.target.hid && c.target.kind==TargetKind::Axis && !c.target.hid_relative)
        hid_known_.try_emplace({*c.target.hid,HidOutputKind::Axis},0);
    for (const auto& c : contributions) extent(c.target);
    out.buttons.assign(button_extent_, false); out.axes.assign(axis_extent_, 0); out.hats.assign(hat_extent_, 0);
    std::map<EventTarget, bool> next_events;
    decltype(held_wheels_) next_wheels;
    std::map<std::pair<TargetKind, std::size_t>, MappingContribution> analog;
    std::map<std::pair<HidOutputSelector, HidOutputKind>, MappingContribution> hid_targets;
    std::map<std::pair<HidOutputSelector, HidOutputKind>, std::int32_t> hat_directions;
    // The target declares composition; source modules only provide values.
    std::vector<std::array<std::int64_t,2>> stick_sums(stick_pairs.size());
    for (const auto& c : contributions) {
        bool stick_axis=false;
        for(std::size_t i=0;i<stick_pairs.size();++i) {
            if(same_axis(c.target,stick_pairs[i].x)) {stick_sums[i][0]+=c.value;stick_axis=true;}
            else if(same_axis(c.target,stick_pairs[i].y)) {stick_sums[i][1]+=c.value;stick_axis=true;}
        }
        if(stick_axis)continue;
        if (c.target.hid) {
            const auto kind = c.target.kind == TargetKind::Button ? HidOutputKind::Button :
                c.target.kind == TargetKind::Hat ? HidOutputKind::Hat :
                c.target.kind == TargetKind::Sensor ? HidOutputKind::Sensor :
                c.target.hid_relative ? HidOutputKind::RelativeAxis : HidOutputKind::Axis;
            const auto key = std::make_pair(*c.target.hid, kind);
            auto it = hid_targets.find(key);
            if (kind == HidOutputKind::Hat && c.target.hat_mask) {
                hat_directions[key] |= c.value;
            } else if (kind == HidOutputKind::RelativeAxis && it != hid_targets.end()) {
                const auto sum=static_cast<std::int64_t>(it->second.value)+c.value;
                it->second.value=static_cast<std::int32_t>(std::clamp(sum,
                    static_cast<std::int64_t>(INT32_MIN),static_cast<std::int64_t>(INT32_MAX)));
            } else if (it == hid_targets.end() || (kind == HidOutputKind::Button ? c.value != 0 : wins(c, it->second)))
                hid_targets.insert_or_assign(key, c);
        } else if (c.target.kind == TargetKind::Button) out.buttons[c.target.channel] = out.buttons[c.target.channel] || c.value != 0;
        else if (c.target.kind == TargetKind::Hat && c.target.hat_mask) out.hats[c.target.channel] |= static_cast<std::uint8_t>(c.value);
        else if(c.target.kind==TargetKind::MouseWheel){
            if(c.value){
                const auto code=static_cast<std::uint16_t>(c.target.channel);
                const auto key=std::make_tuple(c.source,c.binding,code);
                if(next_wheels.insert(key).second&&!held_wheels_.contains(key))
                    out.events.push_back({EventKind::MouseWheel,0,false,float(static_cast<std::int16_t>(code)),0});
            }
        }
        else if (event_target(c.target.kind)) {
            auto& held = next_events[{event_kind(c.target.kind), static_cast<std::uint16_t>(c.target.channel)}];
            held = held || c.value != 0;
        } else {
            const auto key = std::make_pair(c.target.kind, c.target.channel);
            const auto it = analog.find(key);
            if (it == analog.end() || wins(c, it->second)) analog.insert_or_assign(key, c);
        }
    }
    for(std::size_t i=0;i<stick_pairs.size();++i) {
        const double x=stick_sums[i][0]/32767.0,y=stick_sums[i][1]/32767.0;
        const double radius=std::hypot(x,y);
        const double scale=radius>1 ? 1/radius : 1;
        const auto value=[&](double v) {return static_cast<std::int32_t>(std::clamp(std::llround(v*scale*(v<0?32768.0:32767.0)),-32768LL,32767LL));};
        const auto assign=[&](const TargetReference& target,std::int32_t v) {
            if(target.hid)hid_targets.insert_or_assign({*target.hid,HidOutputKind::Axis},MappingContribution{{},0,target,v,0});
            else analog.insert_or_assign({TargetKind::Axis,target.channel},MappingContribution{{},0,target,v,0});
        };
        assign(stick_pairs[i].x,value(x));assign(stick_pairs[i].y,value(y));
    }
    for (const auto& [target, c] : analog) {
        if (target.first == TargetKind::Axis) out.axes[target.second] = static_cast<std::int16_t>(c.value);
        else out.hats[target.second] |= static_cast<std::uint8_t>(c.value);
    }
    for (const auto& [key, neutral] : hid_known_) {
        const auto it = hid_targets.find(key);
        auto value=it == hid_targets.end() ? neutral : it->second.value;
        if(key.second==HidOutputKind::Hat) {
            const auto directions=hat_directions.find(key);
            if(directions!=hat_directions.end())value |= directions->second;
        }
        out.hid_fields.push_back({key.first,key.second,value});
    }
    auto transitions = next_events;
    for (const auto& [target, held] : held_events_) transitions.try_emplace(target, false);
    for (const auto& [target, held] : transitions) {
        const auto it = held_events_.find(target);
        const bool previous = it != held_events_.end() && it->second;
        if (held != previous) out.events.push_back({target.kind, target.code, held, 0, 0});
    }
    held_wheels_=std::move(next_wheels);
    held_events_.clear();
    for (const auto& [target, held] : next_events) if (held) held_events_.emplace(target, true);
    return out;
}
void OutputComposition::append_motion(UnifiedOutputFrame& out, const std::vector<MotionContribution>& motion) const {
    // Additive relative contributions, never persistent state or analog arbitration.
    // Stable binding order; split into exactly representable float integer chunks.
    double x{}, y{};
    for (const auto& m : motion) { x += m.x; y += m.y; }
    while (x || y) {
        const double dx = std::clamp(x,-1'000'000.0,1'000'000.0);
        const double dy = std::clamp(y,-1'000'000.0,1'000'000.0);
        out.events.push_back({EventKind::MouseMotion,0,false,float(dx),float(dy)});
        x -= dx; y -= dy;
    }
}
} // namespace mapper::core
