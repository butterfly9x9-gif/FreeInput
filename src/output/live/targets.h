#pragma once
#include "contracts/virtual_models.h"
#include <vector>
#include <string>
#include <cstdint>

namespace mapper::output::live {
enum class Kind { Key,Mouse,Move,Wheel,Button,Vendor,Hat,Stick,Trigger,Imu,Touch };
struct Port {
    Kind kind;
    std::uint16_t code{};
    int slot{-1};
};
struct Targets {
    std::vector<Port> ports;
    std::vector<const contracts::VirtualModel*> devices;
    bool desktop{};
    explicit Targets(const std::vector<std::string>&);
};
struct DesktopEvent {
    Kind kind;
    unsigned code;
    bool down;
    int x{},y{},notches{};
};
}
