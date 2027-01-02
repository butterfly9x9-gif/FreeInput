#pragma once
#include "core/behavior/samples.h"
#include "core/touch/types.h"
#include <map>

namespace mapper::core::behavior {
// Track the first delivery for this landing. Concurrent recognizers each
// have their own threshold. A later subscriber cannot replay a spent swipe.
class SwipeCycle {
    std::map<int,Time> consumed_;
public:
    void observe(std::span<const Finger> fingers);
    bool accept(int id,Time report,Time subscribed_since){
        return consumed_.try_emplace(id,report).first->second>=subscribed_since;
    }
};
// A processor only sees contacts, the physical click and the report clock.
struct ContactReport {
    std::span<const Finger> fingers;
    Time time;
    bool click;
    SwipeCycle* cycle{};
    unsigned subscribed{};
};
struct TouchState {
    struct Track {
        Vec start,last;
        Time time,started;
        bool began_inside{};
        bool open{},done{};
        Vec point{};
    };
    std::map<int,Track> tracks;
    std::optional<Time> subscribed_since;
    // Local to this continuous region, never shared by the whole surface.
    std::optional<int> owner;
    Signal read(const TouchInput&,ContactReport);
private:
    Signal continuous(const TouchInput&,Time,bool restricted);
};
}
