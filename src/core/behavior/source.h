#pragma once
#include "core/behavior/samples.h"

namespace mapper::core::behavior {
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
