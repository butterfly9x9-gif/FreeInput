#pragma once
#include "core/mapping/basic_motion.h"
namespace mapper::core {
// Edge-triggered, bounded camera sequences. No platform input/output APIs.
class CameraActions {
public:
    static void validate(const BasicProfile&);
    std::vector<MotionContribution> consume(const BasicProfile&,const InputState&,
        std::vector<MappingContribution>&,std::uint64_t);
    std::optional<std::uint64_t> next_deadline() const;
    void erase(const SourceKey& k) { std::erase_if(states_,[&](const auto& v){return !(v.first.first<k)&&!(k<v.first.first);}); }
    void clear() { states_.clear(); }
    void swap(CameraActions& other) {states_.swap(other.states_);}
private:
    struct State {bool down{},running{};std::uint64_t next{};};
    std::map<std::pair<SourceKey,BindingId>,State> states_;
};
}
