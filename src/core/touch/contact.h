#pragma once
#include "core/behavior/samples.h"
#include "core/touch/types.h"
#include <map>

namespace mapper::core::behavior {
// A processor only sees contacts, the physical click and the report clock.
struct ContactReport {
    std::span<const Finger> fingers;
    Time time;
    bool click;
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
    // Local to this continuous region, never shared by the whole surface.
    std::optional<int> owner;
    Signal read(const TouchInput&,ContactReport);
private:
    Signal continuous(const TouchInput&,Time,bool restricted);
};
}
