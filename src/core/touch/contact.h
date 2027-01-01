#pragma once
#include "core/behavior/samples.h"
#include "core/touch/types.h"
#include <map>

namespace mapper::core::behavior {
// One-shot consumption belongs to the landing, not a recognizer. Multiple
// subscribers may receive the same hit in one report, never a later replay.
class SwipeCycle {
    std::map<int,Time> consumed_;
public:
    void observe(std::span<const Finger> fingers);
    bool accept(int id,Time report){
        return consumed_.try_emplace(id,report).first->second==report;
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
    // Local to this continuous region, never shared by the whole surface.
    std::optional<int> owner;
    Signal read(const TouchInput&,ContactReport);
private:
    Signal continuous(const TouchInput&,Time,bool restricted);
};
}
