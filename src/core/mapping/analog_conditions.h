#pragma once
#include "core/state/input_state.h"

namespace mapper::core {
class AnalogConditions {
public:
    void update(const BasicProfile&,const SourceState&,const SourceKey&);
    bool allows(BindingId,const SourceKey&) const;
    void clear() noexcept {states_.clear();}
    void erase(const SourceKey& k) {states_.erase(k);}
    void disable(BindingId);
    void swap(AnalogConditions& other) noexcept {states_.swap(other.states_);}
private:
    struct State {trigger_processing::Digital digital;bool held{};};
    std::map<SourceKey,std::map<BindingId,State>> states_;
};

} // namespace mapper::core
