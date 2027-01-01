#pragma once
#include "core/filters/controls.h"
#include <array>
#include <bitset>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace mapper::core::filters {
using Vector=std::array<double,3>;
using Parameters=std::map<std::string,double>;
struct CurveSpec {
    std::vector<std::array<double,2>> nodes;
    bool smooth{},inverse{};
};
using Curves=std::map<std::string,CurveSpec>;
struct Request {std::string key; Parameters values; Target target{Target::Gyro}; Curves curves{};};
using Requests=std::vector<Request>;
// A hook runs immediately before its operation. Output is the last hook.
enum class Hook { Deadzone, Reduction, Acceleration, Filter, Output, Count };
constexpr size_t index(Hook h){return static_cast<size_t>(h);}
inline constexpr std::array<std::string_view,index(Hook::Count)> hook_names{
    "deadzone","reduction","acceleration","filter","output"
};
using Hooks=std::bitset<hook_names.size()>;
using Axes=std::array<bool,3>;
// Optional observations never participate in signal composition.
struct Reading { Vector value{}; bool active{}; };
struct Sample {
    Vector value;
    double seconds;
    Vector acceleration;
    bool has_acceleration;
    Controls controls{};
    Target target{Target::Gyro};
    Hook hook{Hook::Output};
    Axes skip{};
    std::optional<Reading> monitor{};
};
struct Processor {
    virtual ~Processor()=default;
    virtual bool process(Sample&) noexcept=0;
    virtual void reset() noexcept=0;
    virtual Hooks hooks(Target target)const noexcept{
        Hooks legacy;
        legacy.set(index(target==Target::Stick?Hook::Deadzone:Hook::Output));
        return legacy;
    }
};
struct Factory {
    virtual ~Factory()=default;
    virtual std::unique_ptr<Processor> create(const Request&,int dimension) const=0;
};
// A stateful instance belongs to one measurement stream. Never to a slot.
class Chain {
    struct Step {
        Hooks hooks;
        std::unique_ptr<Processor> processor;
        std::string key;
        std::optional<Reading> last{};
    };
    std::vector<Step> steps;
    Hooks active;
public:
    void prepare(const Requests& requests,int dimension,const Factory* factory){
        steps.clear();
        active.reset();
        if(!factory)return;
        for(auto& r:requests)if(auto p=factory->create(r,dimension)){
            auto at=p->hooks(r.target);
            active|=at;
            steps.push_back({at,std::move(p),r.key});
        }
    }
    bool empty()const{return steps.empty();}
    bool has(Hook h)const{return active[index(h)];}
    Axes apply(Hook h,Vector& v,double dt,const Vector& acceleration,const Controls& controls,Target target=Target::Gyro){
        Axes skip{};
        if(!has(h)||(dt<=0&&target==Target::Gyro))return skip;
        for(auto& step:steps)if(step.hooks[index(h)]){
            Sample s{v,dt,acceleration,acceleration!=Vector{},controls,target,h};
            const bool valid=step.processor->process(s);
            step.last=valid?s.monitor:std::nullopt;
            if(!valid)continue;
            v=s.value;
            // A later script cannot revoke an earlier bypass or enable a disabled module.
            for(size_t i=0;i<skip.size();++i)skip[i]|=s.skip[i];
        }
        return skip;
    }
    void readings(auto emit)const{
        for(const auto& step:steps)if(step.last)emit(step.key,*step.last);
    }
    void reset(){for(auto& step:steps){step.last.reset();step.processor->reset();}}
};
}
