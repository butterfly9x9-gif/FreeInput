#pragma once
#include "core/state/input_state.h"
#include <algorithm>
namespace mapper::core::axis_composition {
inline double normalize(std::int32_t raw,bool unipolar) {
    return unipolar?(double(raw)+32768)/65535:double(raw)/(raw<0?32768.:32767.);
}
// Layout semantics only. No physical device or protocol-specific interpretation.
inline std::optional<std::array<double,2>> value(const std::vector<AxisComponentSource>& parts,const SourceState& state) {
    std::array<double,2> result{};
    for(const auto& part:parts){
        const auto sample=state.channel(part.source);if(!sample.valid)return {};
        auto v=normalize(sample.value,part.unipolar);
        if(part.positive_half)v=std::max(0.,v);
        result[part.vertical?1:0]+=v*part.sign;
    }
    for(auto& v:result)v=std::clamp(v,-1.,1.);
    return result;
}
} // namespace mapper::core::axis_composition
