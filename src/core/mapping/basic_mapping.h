#pragma once
#include "core/state/input_state.h"

namespace mapper::core {
// Contributions are the seam for future processing/temporal conditions.
struct MappingContribution {
    SourceKey source;
    BindingId binding{};
    TargetReference target;
    std::int32_t value{};
    int priority{};
};
class BasicMapping {
public:
    static void validate(const BasicProfile&);
    static std::vector<MappingContribution> evaluate(const BasicProfile&, const InputState&,
                                                     const class TemporalState* = nullptr);
};
// Shared normalized Basic-axis evaluation; no Gyro or touch state.
std::optional<std::array<double,2>> basic_stick_value(const BasicBinding&,const SourceState&);
std::optional<double> basic_axis_value(const BasicBinding&,const SourceState&);

} // namespace mapper::core
