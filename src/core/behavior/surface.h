#pragma once
#include "core/behavior/routes.h"

namespace mapper::core::behavior {
class Surface {
    struct Owner {Slot route;int id;bool operator==(const Owner&)const=default;};
    struct Request {Owner owner;int slot;Vec point;};
    std::array<std::optional<Owner>,2> owners_;
    std::array<Finger,2> fingers_{};
    std::vector<Request> requests_;
    int next_{};
    bool clicked_{},down_{},native_{};
public:
    void begin(){clicked_=native_=false;requests_.clear();}
    void passthrough(std::span<const Finger>);
    void click(){clicked_=true;}
    void request(Slot route,int slot,Vec v){if(!native_)requests_.push_back({{route,-1},slot,v});}
    void finish(Slot,Time,std::vector<Change>&);
};
}
