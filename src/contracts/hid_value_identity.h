#pragma once
#include "contracts/hid_semantics.h"

namespace mapper::input {
// Descriptor identity only. A repeated Variable value array is one declared
// field with several elements; it is not several independent field selectors.
// This does not decide whether those elements represent time samples. That
// interpretation belongs to the consumer of the declared Usage.
inline std::uint16_t hid_value_occurrence(const HidInputDescription& d,std::size_t index) {
    const auto& field=d.fields.at(index);
    std::uint16_t occurrence=0;
    for(std::size_t i=0;i<index;++i) {
        const auto& prior=d.fields[i];
        if(prior.report_id==field.report_id && prior.link_collection==field.link_collection &&
           prior.usage_page==field.usage_page && prior.usage==field.usage &&
           (!prior.value_array || !prior.array_slot))++occurrence;
    }
    if(field.value_array && field.array_slot && occurrence)--occurrence;
    return occurrence;
}
}
