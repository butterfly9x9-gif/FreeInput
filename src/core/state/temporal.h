#pragma once
#include "core/mapping/advanced_buttons.h"
#include "core/mapping/analog_conditions.h"

namespace mapper::core {
// Per-logical-source conditions and press-cycle timing. No Mapping transforms,
// output ownership, clock reads, timers, threads or backend calls.
class TemporalState {
public:
    bool synthetic(BindingId id,const SourceKey& key) const {return advanced_.synthetic(id,key);}
    std::uint64_t generation(BindingId id,const SourceKey& key) const {return advanced_.generation(id,key);}
    static void validate(const BasicProfile&);
    void update(const BasicProfile&, const InputState&, const SourceKey&, std::uint64_t);
    void advance(std::uint64_t);
    bool allows(const BasicBinding&, const SourceKey&, const SourceState&) const;
    std::optional<std::uint64_t> next_deadline() const noexcept;
    void disable(BindingId);
    void erase(const SourceKey&);
    void clear() noexcept;
    void rebuild(const BasicProfile&, const InputState&, std::uint64_t);
    void finish_pulses() noexcept { taps_.clear(); }
    bool has_pulses() const noexcept { return !taps_.empty(); }
    void swap(TemporalState& other) noexcept { layers_.swap(other.layers_); cycles_.swap(other.cycles_); taps_.swap(other.taps_); advanced_.swap(other.advanced_); analog_.swap(other.analog_); }
private:
    struct CycleKey {
        SourceKey source;
        BindingId binding{};
        bool operator<(const CycleKey&) const noexcept;
    };
    struct Cycle { std::uint64_t deadline{}; bool hold{}; };
    bool conditions(const BasicBinding&, const SourceKey&, const SourceState&) const;
    std::map<SourceKey, std::map<LayerId, bool>> layers_;
    std::map<CycleKey, Cycle> cycles_;
    std::vector<CycleKey> taps_;
    AdvancedButtons advanced_;
    AnalogConditions analog_;
};

} // namespace mapper::core
