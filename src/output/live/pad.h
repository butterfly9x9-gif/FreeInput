#pragma once
#include "output/live/report.h"
#include "output/live/targets.h"
#include <array>
#include <bitset>

namespace mapper::output::live {
struct Stamp {
    std::uint64_t arrival{},instance{},sequence{};
    std::uint8_t basis{};
};
struct Motion {
    std::array<double,3> gyro{},accel{};
    std::uint64_t measurement{},segment{};
    double interval{};
};
// State is per physical destination. Held values survive writes, packet
// samples and history resets are consumed exactly once on acknowledgement.
class Pad {
    const contracts::VirtualModel& model_;
    std::bitset<32> buttons_,vendor_,hat_;
    std::array<double,6> axes_{};
    struct Contact {bool down;unsigned id;double x,y;};
    std::array<Contact,2> contacts_{};
    Motion motion_{};
    Report report_;
    std::uint64_t sequence_{};
    std::uint16_t ordinal_{};
    bool seen_{},dirty_{};
public:
    explicit Pad(const contracts::VirtualModel&);
    void set(Port,bool down,double x,double y);
    void contact(int slot,bool down,unsigned id=0,double x=0,double y=0);
    void motion(const Motion*,Stamp);
    const Report& encode();
    void accepted();
    void center();
    bool dirty()const{return dirty_;}
};
}
