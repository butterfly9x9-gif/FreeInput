#pragma once
#include "core/state/input_state.h"

namespace mapper::core {
// Advanced button coordination shares TemporalState's lifecycle and deadline
// channel. It produces truth values, never owns or submits output devices.
class AdvancedButtons {
public:
    bool synthetic(BindingId,const SourceKey&) const;
    std::uint64_t generation(BindingId,const SourceKey&) const;
    static void validate(const BasicProfile&);
    void update(const BasicProfile&,const SourceState&,const SourceKey&,std::uint64_t);
    void advance(std::uint64_t);
    bool allows(BindingId,const SourceKey&) const;
    std::optional<std::uint64_t> next_deadline() const noexcept;
    void erase(const SourceKey& key) { sources_.erase(key); }
    void clear() noexcept { sources_.clear(); }
    void disable(BindingId);
    void swap(AdvancedButtons& other) noexcept { sources_.swap(other.sources_); }
private:
    struct Track { SourceReference source; bool down{}, valid{}; std::optional<std::uint64_t> pressed; };
    struct Group {
        SourceReference source;
        button_behavior::Engine engine;
        std::vector<std::pair<BindingId,button_behavior::Action>> actions;
        std::map<BindingId,bool> regular_interruptible;
        bool physical_down{}, activator_contract{};
        std::vector<SourceReference> chord;
        std::uint64_t pulse_until{};
        bool blocked{}, chord_active{}, chord_consumed{};
    };
    struct Chord {
        SourceReference source;
        std::vector<SourceReference> members;
        chord_condition::Rule rule;
        bool active{},blocked{},exclusive{};
        std::uint64_t generation{};
    };
    struct State { bool initialized{};std::vector<Track> tracks; std::map<BindingId,Group> groups;std::map<BindingId,Chord> chords; };
    std::map<SourceKey,State> sources_;
};

} // namespace mapper::core
