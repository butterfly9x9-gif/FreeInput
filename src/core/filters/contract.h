#pragma once
#include <array>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace mapper::core::filters {
using Vector=std::array<double,3>;
using Parameters=std::map<std::string,double>;
struct Request {std::string key; Parameters values;};
using Requests=std::vector<Request>;
struct Sample {
    Vector value;
    double seconds;
    Vector acceleration;
    bool has_acceleration;
};
struct Processor {
    virtual ~Processor()=default;
    virtual bool process(Sample&) noexcept=0;
    virtual void reset() noexcept=0;
};
struct Factory {
    virtual ~Factory()=default;
    virtual std::unique_ptr<Processor> create(const Request&,int dimension) const=0;
};
// A stateful instance belongs to one measurement stream. Never to a slot.
class Chain {
    std::vector<std::unique_ptr<Processor>> steps;
public:
    void prepare(const Requests& requests,int dimension,const Factory* factory){
        if(!factory)return;
        for(auto& r:requests)if(auto p=factory->create(r,dimension))steps.push_back(std::move(p));
    }
    void apply(Vector& v,double dt,const Vector& acceleration){
        if(steps.empty()||dt<=0)return;
        Sample s{v,dt,acceleration,acceleration!=Vector{}};
        for(auto& p:steps){
            if(p->process(s))v=s.value;
            else s.value=v;
        }
    }
    void reset(){for(auto& p:steps)p->reset();}
};
}
