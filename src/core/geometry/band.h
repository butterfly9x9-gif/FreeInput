#pragma once
#include <optional>

namespace mapper::core::geometry {
// The sampler owns the previous hit. A profile can be shared across streams.
template<class T> struct Band {
    T lo,hi;
    bool contains(T value,bool includeUpper=true)const noexcept{
        return value>=lo && (value<hi || (includeUpper && value==hi));
    }
    bool covers(Band start,T minimum,T maximum)const noexcept{
        return minimum<=lo && lo<=start.lo && start.lo<start.hi && start.hi<=hi && hi<=maximum;
    }
    Band limits(const std::optional<Band>& hold,bool active)const noexcept{
        return active && hold ? *hold : *this;
    }
};
}
