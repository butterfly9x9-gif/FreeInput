#pragma once
#include "core/behavior/source.h"
#include "core/filters/controls.h"
#include <vector>

namespace mapper::core::behavior {
// Resolve logical ports at plan construction, never infer them from a device ID at run time.
struct ControlContext {
    std::array<Component,6> analog{};
    Component click;
    std::vector<std::string> names;
    filters::Controls read(const Observation& f)const{
        filters::Controls c;
        for(size_t i=0;i<4;++i)c.sticks[i]=analog[i].read(f);
        for(size_t i=0;i<2;++i)c.triggers[i]=analog[i+4].read(f);
        c.names=names;
        c.buttons=f.keys;
        c.hats=f.hats;
        c.contacts=f.fingers;
        c.pressed=click.read(f)>0;
        return c;
    }
};
}
