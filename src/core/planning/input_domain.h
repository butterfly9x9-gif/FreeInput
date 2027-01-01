#pragma once
#include "core/planning/graph.h"
#include <algorithm>
#include <compare>

namespace mapper::core::planning {
// An input operation is independent of the behavior it feeds, its destination,
// its thresholds and the editor's instance/slot IDs. Modifiers are dependencies,
// not additional keys that the operation consumes.
struct InputDomain {
    string endpoint,area;
    Signal signal{};
    behavior::TouchInput::Action surface{};
    behavior::Gesture gesture{};
    unsigned direction{};
    bool region{};
    chord_condition::Mode order{};
    chord_condition::Match match{};
    std::vector<string> members;
    auto operator<=>(const InputDomain&)const=default;
};
inline InputDomain input_domain(const Input& input){
    const auto& processor=*input.processor;
    const auto& channel=processor.channel;
    InputDomain key;
    key.endpoint=processor.endpoint;
    key.signal=input.signal;
    key.gesture=input.rule.gesture;
    if(channel.touch){key.area=channel.touch->area;key.surface=channel.touch->action;}
    if(input.pose)key.direction=input.pose->index;
    if(input.swipe_mask)key.direction=input.swipe_mask;
    // A whole-stick mapping and an extra ring are independent operations.
    // Competing regions share the domain only at actual points of overlap.
    key.region=input.region&&!input.region->whole();
    if(key.gesture==behavior::Gesture::Chord){
        key.order=input.rule.chord.mode;
        key.match=input.rule.chord.match;
        key.members=input.members;
        std::ranges::sort(key.members);
    }
    return key;
}
}
