#pragma once
#include "core/behavior/samples.h"

namespace mapper::core::behavior {
// Shared by condition evaluation and hardware preview. Display angles
// and rounded slider percentages have no part in these decisions.
inline bool motion_engaged(const auto& rate){
    for(double a:rate)if(std::abs(a)>.1)return true;
    return false;
}
inline bool level_engaged(double magnitude){return magnitude>=.5;}
inline double trigger_travel(int axis){return (axis+32768.)/65535.;}
enum class Field {None,Button,Hat,Axis,Trigger,Motion};
struct Component {
    Field field{};
    int index{},bit{},half{};
    double read(const Observation&) const;
};
struct Source {
    enum class Kind {Single,Pair,Stick,Trigger,Combined,Opposed} kind{};
    std::array<Component,4> parts{};
    bool sameX{},sameY{},contact{};
    Vec pair(const Observation&) const;
    double scalar(const Observation&) const;
    bool engaged(const Observation&) const;
};
}
