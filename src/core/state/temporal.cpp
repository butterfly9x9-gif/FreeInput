#include "core/state/temporal.h"

#include <algorithm>
#include <limits>
#include <set>
#include <stdexcept>

namespace mapper::core {
namespace {
bool equal_source(const SourceKey& a, const SourceKey& b) { return !(a < b) && !(b < a); }
bool selected(const SourceReference& r, const SourceKey& key) { return r.matches(key); }
}
bool TemporalState::CycleKey::operator<(const CycleKey& other) const noexcept {
    if (source < other.source) return true;
    if (other.source < source) return false;
    return binding < other.binding;
}
void TemporalState::validate(const BasicProfile& p) {
    AdvancedButtons::validate(p);
    std::set<LayerId> layers;
    for (const auto& l : p.layers) {
        if (!l.layer || !layers.insert(l.layer).second || l.button.kind != SourceKind::Button ||
            l.button.hid ||
            l.button.channel == std::numeric_limits<std::size_t>::max() ||
            (l.mode != LayerMode::Momentary && l.mode != LayerMode::Toggle))
            throw std::invalid_argument("invalid/duplicate layer or activator");
    }
    for (const auto& b : p.bindings) {
        const auto& c = b.condition;
        if (c.layer && !layers.contains(*c.layer)) throw std::invalid_argument("undefined layer");
        std::set<std::size_t> chord;
        for (auto button : c.chord_buttons)
            if (button == std::numeric_limits<std::size_t>::max() || !chord.insert(button).second)
                throw std::invalid_argument("invalid/duplicate chord button");
        if (c.mode != TemporalMode::Direct && c.mode != TemporalMode::Tap && c.mode != TemporalMode::Hold)
            throw std::invalid_argument("unknown temporal mode");
        if (c.mode != TemporalMode::Direct) {
            if (!c.threshold_ns || (b.source.kind != SourceKind::Button && !(b.source.kind==SourceKind::Hat && (b.source.hat_mask==1||b.source.hat_mask==2||b.source.hat_mask==4||b.source.hat_mask==8))) ||
                (!b.target.hat_mask && b.target.kind != TargetKind::Keyboard && b.target.kind != TargetKind::MouseButton &&
                 b.target.kind != TargetKind::Action))
                throw std::invalid_argument("Tap/Hold requires Button and ordered digital-event target with positive threshold");
            // One overlapping source-button cycle uses one classification
            // boundary. Multiple targets may subscribe to that same decision.
            for (const auto& other : p.bindings) {
                if (other.id >= b.id || other.condition.mode == TemporalMode::Direct ||
                    other.source.channel != b.source.channel || other.source.kind != b.source.kind || other.source.hat_mask != b.source.hat_mask) continue;
                const bool overlap = other.source.overlaps(b.source);
                if (overlap && b.source.hid==other.source.hid &&
                    other.condition.threshold_ns != c.threshold_ns)
                    throw std::invalid_argument("overlapping Tap/Hold source requires one threshold");
            }
        }
    }
}
bool TemporalState::conditions(const BasicBinding& b, const SourceKey& key, const SourceState& state) const {
    if (!b.enabled || !selected(b.source,key)) return false;
    if (b.condition.layer) {
        const auto source = layers_.find(key);
        if (source == layers_.end()) return false;
        const auto l = source->second.find(*b.condition.layer);
        if (l == source->second.end() || !l->second) return false;
    }
    for (auto button : b.condition.chord_buttons) {
        const auto c = state.channel(SourceKind::Button,button);
        if (!c.valid || !c.held) return false;
    }
    return true;
}
void TemporalState::update(const BasicProfile& p, const InputState& state, const SourceKey& key, std::uint64_t now) {
    taps_.clear();
    const auto* s = state.find(key);
    if (!s) return;
    advanced_.update(p,*s,key,now);
    analog_.update(p,*s,key);
    // Conditions are updated first, so bindings see same-frame layer activation.
    for (const auto& l : p.layers) {
        if (!selected(l.button,key)) continue;
        const auto button = s->channel(SourceKind::Button,l.button.channel);
        auto& active = layers_[key][l.layer];
        if (!button.valid) active = false;
        else if (l.mode == LayerMode::Momentary) active = button.held;
        else if (button.pressed) active = !active;
    }
    for (const auto& b : p.bindings) {
        if (b.condition.mode == TemporalMode::Direct) continue;
        const CycleKey cycle_key{key,b.id};
        const auto button = s->digital_channel(b.source);
        if (!conditions(b,key,*s) || !button.valid) { cycles_.erase(cycle_key); continue; }
        auto cycle = cycles_.find(cycle_key);
        if (button.pressed) {
            if (b.condition.threshold_ns > std::numeric_limits<std::uint64_t>::max() - now)
                throw std::invalid_argument("temporal deadline overflow");
            cycles_.insert_or_assign(cycle_key,Cycle{now + b.condition.threshold_ns,false});
        } else if (button.released && cycle != cycles_.end()) {
            if (b.condition.mode == TemporalMode::Tap && now < cycle->second.deadline && !cycle->second.hold)
                taps_.push_back(cycle_key);
            cycles_.erase(cycle_key);
        }
    }
}
void TemporalState::advance(std::uint64_t now) {
    taps_.clear();
    advanced_.advance(now);
    for (auto& [key,cycle] : cycles_) if (now >= cycle.deadline) cycle.hold = true;
}
bool TemporalState::allows(const BasicBinding& b, const SourceKey& key, const SourceState& state) const {
    if (!conditions(b,key,state)) return false;
    if (b.button_behavior) return advanced_.allows(b.id,key);
    if (b.axis_digital && b.axis_digital->release_threshold) return analog_.allows(b.id,key);
    if (b.condition.mode == TemporalMode::Direct) return true;
    const CycleKey target{key,b.id};
    if (b.condition.mode == TemporalMode::Tap)
        return std::any_of(taps_.begin(),taps_.end(),[&](const auto& t) { return !(t < target) && !(target < t); });
    const auto it = cycles_.find(target);
    return it != cycles_.end() && it->second.hold && state.digital_channel(b.source).held;
}
std::optional<std::uint64_t> TemporalState::next_deadline() const noexcept {
    std::optional<std::uint64_t> next=advanced_.next_deadline();
    for (const auto& [key,c] : cycles_) {
        if (!c.hold && (!next || c.deadline < *next)) next = c.deadline;
    }
    return next;
}
void TemporalState::disable(BindingId id) {
    advanced_.disable(id);
    analog_.disable(id);
    std::erase_if(cycles_,[=](const auto& item) { return item.first.binding == id; });
    std::erase_if(taps_,[=](const auto& item) { return item.binding == id; });
}
void TemporalState::erase(const SourceKey& key) {
    advanced_.erase(key);
    analog_.erase(key);
    layers_.erase(key);
    std::erase_if(cycles_,[&](const auto& item) { return equal_source(item.first.source,key); });
    std::erase_if(taps_,[&](const auto& item) { return equal_source(item.source,key); });
}
void TemporalState::clear() noexcept { layers_.clear(); cycles_.clear(); taps_.clear(); advanced_.clear(); analog_.clear(); }
void TemporalState::rebuild(const BasicProfile& profile, const InputState& state, std::uint64_t now) {
    clear();
    // Config replacement is not a physical press. Retain held state for
    // momentary/chord rules, but reset toggles and require fresh Tap/Hold edges.
    for (const auto& [key,source] : state.sources()) {
        for (const auto& l : profile.layers) if (selected(l.button,key))
            layers_[key][l.layer] = l.mode == LayerMode::Momentary &&
                source.channel(SourceKind::Button,l.button.channel).held;
    }
    (void)now; // no deadlines are armed by a configuration event
}
} // namespace mapper::core
