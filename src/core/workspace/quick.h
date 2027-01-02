#pragma once
#include "core/workspace/resolver.h"
#include <optional>
#include <cstdint>
#include <stdexcept>

namespace mapper::core::workspace {
struct Pair { Id input, output; };
// Both instantaneous pad picks and time-window captures use the same
// hysteresis and can be driven without an editor.
struct QuickLevels {
    static constexpr int trigger_on=55,trigger_off=35,stick_on=65,stick_off=38,window_ms=65;
    static void apply(Resources& down,const Resources& held,const std::map<Id,double>& levels,bool stick){
        for(const auto& [id,value]:levels){
            if(!(value>=0&&value<=1))throw std::invalid_argument("invalid travel");
            int threshold=held.contains(id)?(stick?stick_off:trigger_off):(stick?stick_on:trigger_on);
            if(value>=threshold/100.)down.insert(id);
            else down.erase(id);
        }
    }
};
struct QuickWindow {
    Resources held, inputs, outputs;
    std::optional<uint64_t> start;
    uint64_t last{};
    bool wait_release{};
    // Caller supplies monotonic milliseconds, pressed levels and normalized travel.
    // A sample at the deadline belongs to the next window.
    std::optional<Pair> sample(uint64_t now, Resources down, const Resources& keys,
                               const std::map<Id, double>& travel) {
        if (now < last) throw std::invalid_argument("nonmonotonic quick sample");
        last = now;
        QuickLevels::apply(down,held,travel,false);
        held = std::move(down);
        if (start && now - *start >= QuickLevels::window_ms) {
            start.reset();
            wait_release = !held.empty() || !keys.empty();
            if (inputs.size() != 1 || outputs.size() != 1) throw std::invalid_argument("ambiguous quick pair");
            return Pair{*inputs.begin(), *outputs.begin()};
        }
        if (wait_release) { wait_release = !held.empty() || !keys.empty(); return {}; }
        if (!start && !held.empty() && !keys.empty()) {
            start = now;
            inputs.clear(); outputs.clear();
        }
        if (start) {
            inputs.insert(held.begin(), held.end());
            outputs.insert(keys.begin(), keys.end());
        }
        return {};
    }
};
inline int rank_pair(bool left, bool right, bool missing_input, bool missing_output,
                     bool known_input, bool known_output) {
    if (left && right) return 0;
    if ((left && missing_output) || (right && missing_input)) return 1;
    if (known_input && known_output) return 2;
    return known_input || known_output ? 3 : 4;
}
}
